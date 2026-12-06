package com.voxelflow.neoforge.mixin;

import com.mojang.blaze3d.systems.RenderSystem;
import com.voxelflow.nativebridge.VoxelFlowNative;
import com.voxelflow.neoforge.client.VoxelFlowAtlasCache;
import it.unimi.dsi.fastutil.objects.ObjectArrayList;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.chunk.SectionRenderDispatcher;
import net.minecraft.core.BlockPos;
import net.minecraft.world.level.LightLayer;
import net.minecraft.world.level.chunk.LevelChunk;
import net.minecraft.world.level.chunk.LevelChunkSection;
import net.minecraft.world.phys.Vec3;
import org.joml.Matrix4f;
import org.lwjgl.system.MemoryUtil;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

@Mixin(LevelRenderer.class)
public final class LevelRendererMixin {
    @Shadow @Final private ObjectArrayList<SectionRenderDispatcher.RenderSection> visibleSections;
    @Shadow @Final private Minecraft minecraft;
    @Shadow private ClientLevel level;

    private static final int SEC_INPUT_BYTES = 21248;
    private static final int OFF_BLOCK_TEX   = 0;
    private static final int OFF_OPAQUE_X    = 11712;
    private static final int OFF_LIGHT_CELLS = 13056;

    private static final ByteBuffer SEC_BUF = MemoryUtil.memAlloc(SEC_INPUT_BYTES).order(ByteOrder.LITTLE_ENDIAN);
    private static final ByteBuffer VP_BUF  = MemoryUtil.memAlloc(64).order(ByteOrder.LITTLE_ENDIAN);
    private static final Matrix4f   VP_TMP  = new Matrix4f();
    private static final BlockPos.MutableBlockPos MPOS = new BlockPos.MutableBlockPos();
    private static final short[] TMP_TEX = new short[18 * 18 * 18];
    private static int dbgFrame = 0;
    private static int scanCursor = 0;

    @Inject(method = "initOutline", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipOutlineFbo(CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "initTransparency", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipTransparencyFbo(CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "shouldShowEntityOutlines", at = @At("HEAD"), cancellable = true)
    private void voxelflow$disableEntityOutlines(CallbackInfoReturnable<Boolean> cir) {
        cir.setReturnValue(false);
    }

    @Inject(method = "setSectionDirty(IIIZ)V", at = @At("HEAD"))
    private void voxelflow$invalidateSection(int sx, int sy, int sz, boolean flag, CallbackInfo ci) {
        VoxelFlowNative.worldInvalidateSection(sx, sy, sz);
    }

    @Inject(method = "renderSectionLayer", at = @At("HEAD"), cancellable = true)
    private void voxelflow$renderSolidGL46(RenderType rt, double camX, double camY, double camZ,
                                           Matrix4f frustumMat, Matrix4f projMat, CallbackInfo ci) {
        if (rt != RenderType.solid() || this.level == null) return;

        int meshedThisFrame = 0;
        int nVis = this.visibleSections.size();
        if (nVis > 0) {
            if (scanCursor >= nVis) scanCursor = 0;
            for (int step = 0; step < nVis && meshedThisFrame < 32; step++) {
                int idx = (scanCursor + step) % nVis;
                SectionRenderDispatcher.RenderSection sec = this.visibleSections.get(idx);
                BlockPos origin = sec.getOrigin();
                int sx = origin.getX() >> 4;
                int sy = origin.getY() >> 4;
                int sz = origin.getZ() >> 4;
                if (!VoxelFlowNative.worldHasSection(sx, sy, sz)) {
                    int fcnt = packAndUploadSection(this.level, sx, sy, sz);
                    if (fcnt > 0) {
                        meshedThisFrame++;
                    }
                }
                scanCursor = (idx + 1) % nVis;
            }
        }
        if ((dbgFrame++ % 120) == 0) {
            System.out.println("[VoxelFlow][World] vis=" + nVis
                    + " cachedSec=" + VoxelFlowNative.worldGetSectionCount()
                    + " faces=" + VoxelFlowNative.worldGetFaceCount()
                    + " meshedNow=" + meshedThisFrame);
        }

        VP_TMP.set(projMat).mul(frustumMat);
        VP_BUF.clear();
        VP_TMP.get(0, VP_BUF);

        Vec3 look = this.minecraft.gameRenderer.getMainCamera().getLookVector() != null
                ? new Vec3(this.minecraft.gameRenderer.getMainCamera().getLookVector())
                : new Vec3(0, 0, 1);
        float renderDist = this.minecraft.options.getEffectiveRenderDistance() * 16.0f;
        float[] fog = RenderSystem.getShaderFogColor();

        RenderSystem.enableDepthTest();
        RenderSystem.depthMask(true);
        RenderSystem.disableBlend();
        RenderSystem.enableCull();

        VoxelFlowNative.worldDrawSolid(
                VP_BUF,
                (float) camX, (float) camY, (float) camZ,
                (float) look.x, (float) look.y, (float) look.z,
                fog[0], fog[1], fog[2],
                renderDist
        );
        ci.cancel();
    }

    private static int packAndUploadSection(ClientLevel level, int sx, int sy, int sz) {
        var src = level.getChunkSource();
        LevelChunk centerChunk = src.getChunkNow(sx, sz);
        if (centerChunk == null) return -1;
        if (src.getChunkNow(sx + 1, sz) == null || src.getChunkNow(sx - 1, sz) == null
         || src.getChunkNow(sx, sz + 1) == null || src.getChunkNow(sx, sz - 1) == null) {
            return -1;
        }
        int secIdx = level.getSectionIndexFromSectionY(sy);
        if (secIdx < 0 || secIdx >= centerChunk.getSectionsCount()) return -1;
        LevelChunkSection centerSec = centerChunk.getSection(secIdx);

        int bx0 = sx << 4;
        int by0 = sy << 4;
        int bz0 = sz << 4;

        MemoryUtil.memSet(SEC_BUF, 0);

        boolean anySolid = false;
        for (int y = 0; y < 18; y++) {
            int wy = by0 + y - 1;
            for (int x = 0; x < 18; x++) {
                int wx = bx0 + x - 1;
                int opaqueMask = 0;
                int rowBase = (y * 18 + x) * 18;
                boolean innerYX = (y >= 1 && y <= 16 && x >= 1 && x <= 16);

                for (int z = 0; z < 18; z++) {
                    int wz = bz0 + z - 1;
                    int layer = 0;
                    if (innerYX && z >= 1 && z <= 16 && !centerSec.hasOnlyAir()) {
                        layer = VoxelFlowAtlasCache.getLayerForState(centerSec.getBlockState(x - 1, y - 1, z - 1));
                    } else {
                        MPOS.set(wx, wy, wz);
                        layer = VoxelFlowAtlasCache.getLayerForState(level.getBlockState(MPOS));
                    }
                    TMP_TEX[rowBase + z] = (short) layer;
                    if (layer > 0) {
                        SEC_BUF.putShort(OFF_BLOCK_TEX + ((rowBase + z) << 1), (short) layer);
                        opaqueMask |= (1 << z);
                        if (innerYX && z >= 1 && z <= 16) anySolid = true;
                    }
                }
                if (opaqueMask != 0) {
                    SEC_BUF.putInt(OFF_OPAQUE_X + ((y * 18 + x) << 2), opaqueMask);
                }
            }
        }

        if (anySolid) {
            var lightEngine = level.getLightEngine();
            var skyLayer = lightEngine.getLayerListener(LightLayer.SKY);
            var blkLayer = lightEngine.getLayerListener(LightLayer.BLOCK);
            final int[] DX = { 0,  0, 1, -1, 0,  0};
            final int[] DY = { 0,  0, 0,  0, 1, -1};
            final int[] DZ = { 1, -1, 0,  0, 0,  0};

            for (int y = 1; y <= 16; y++) {
                int wy = by0 + y - 1;
                for (int z = 1; z <= 16; z++) {
                    int wz = bz0 + z - 1;
                    int cellBase = ((y - 1) << 8) | ((z - 1) << 4);
                    for (int x = 1; x <= 16; x++) {
                        int idx = (y * 18 + x) * 18 + z;
                        if (TMP_TEX[idx] == 0) continue;

                        int wx = bx0 + x - 1;
                        int maxSky = 0;
                        int maxBlk = 0;
                        for (int d = 0; d < 6; d++) {
                            int nx = x + DX[d];
                            int ny = y + DY[d];
                            int nz = z + DZ[d];
                            if (TMP_TEX[(ny * 18 + nx) * 18 + nz] == 0) {
                                MPOS.set(wx + DX[d], wy + DY[d], wz + DZ[d]);
                                int s = skyLayer.getLightValue(MPOS) & 15;
                                int b = blkLayer.getLightValue(MPOS) & 15;
                                if (s > maxSky) maxSky = s;
                                if (b > maxBlk) maxBlk = b;
                            }
                        }
                        int packed = (maxSky << 12) | (maxBlk << 8) | (maxBlk << 4) | maxBlk;
                        SEC_BUF.putShort(OFF_LIGHT_CELLS + ((cellBase | (x - 1)) << 1), (short) packed);
                    }
                }
            }
        }

        return VoxelFlowNative.worldMeshAndUpload(sx, sy, sz, SEC_BUF);
    }
}
