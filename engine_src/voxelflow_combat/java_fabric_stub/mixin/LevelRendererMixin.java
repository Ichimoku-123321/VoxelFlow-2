package com.voxelflow.fabric.mixin;

import com.mojang.blaze3d.systems.RenderSystem;
import com.voxelflow.fabric.client.VoxelFlowAtlasCache;
import com.voxelflow.nativebridge.VoxelFlowNative;
import it.unimi.dsi.fastutil.objects.ObjectArrayList;
import net.minecraft.client.Minecraft;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.chunk.SectionRenderDispatcher;
import net.minecraft.core.BlockPos;
import net.minecraft.world.level.chunk.LevelChunk;
import net.minecraft.world.level.chunk.LevelChunkSection;
import net.minecraft.world.level.levelgen.Heightmap;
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
    private static int scanCursor = 0;
    private static final int[] DIRTY_Q = new int[64 * 3];
    private static int dirtyQCount = 0;
    private static boolean glReady = true;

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
        if (dirtyQCount < 64) {
            int base = dirtyQCount * 3;
            DIRTY_Q[base] = sx;
            DIRTY_Q[base + 1] = sy;
            DIRTY_Q[base + 2] = sz;
            dirtyQCount++;
        }
    }

    @Inject(method = "renderSectionLayer", at = @At("HEAD"), cancellable = true)
    private void voxelflow$renderSolidGL46(RenderType rt, double camX, double camY, double camZ,
                                           Matrix4f frustumMat, Matrix4f projMat, CallbackInfo ci) {
        if (!glReady || rt != RenderType.solid() || this.level == null) return;

        for (int q = 0; q < dirtyQCount; q++) {
            int base = q * 3;
            packAndUploadSection(this.level, DIRTY_Q[base], DIRTY_Q[base + 1], DIRTY_Q[base + 2]);
        }
        dirtyQCount = 0;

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

        VP_TMP.set(projMat).mul(frustumMat);
        VP_BUF.clear();
        VP_TMP.get(0, VP_BUF);

        Vec3 look = this.minecraft.gameRenderer.getMainCamera().getLookVector() != null
                ? new Vec3(this.minecraft.gameRenderer.getMainCamera().getLookVector())
                : new Vec3(0, 0, 1);
        float renderDist = this.minecraft.options.getEffectiveRenderDistance() * 16.0f;
        float[] fog = RenderSystem.getShaderFogColor();
        float timeOfDay = this.level.getTimeOfDay(1.0f);

        RenderSystem.enableDepthTest();
        RenderSystem.depthMask(true);
        RenderSystem.disableBlend();
        RenderSystem.enableCull();

        VoxelFlowNative.worldDrawSolid(
                VP_BUF,
                (float) camX, (float) camY, (float) camZ,
                (float) look.x, (float) look.y, (float) look.z,
                fog[0], fog[1], fog[2],
                timeOfDay,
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

        /* Pack block textures, opaque bitmasks, and C11 light seeds (zero LightEngine calls!) */
        for (int y = 0; y < 18; y++) {
            int wy = by0 + y - 1;
            for (int x = 0; x < 18; x++) {
                int wx = bx0 + x - 1;
                int opaqueMask = 0;
                int rowBase = (y * 18 + x) * 18;
                boolean innerYX = (y >= 1 && y <= 16 && x >= 1 && x <= 16);

                for (int z = 0; z < 18; z++) {
                    int wz = bz0 + z - 1;
                    int info;
                    if (innerYX && z >= 1 && z <= 16 && !centerSec.hasOnlyAir()) {
                        info = VoxelFlowAtlasCache.getLayerForState(centerSec.getBlockState(x - 1, y - 1, z - 1));
                    } else {
                        MPOS.set(wx, wy, wz);
                        info = VoxelFlowAtlasCache.getLayerForState(level.getBlockState(MPOS));
                    }
                    int layer = info & 0xFFFF;
                    if (layer > 0) {
                        SEC_BUF.putShort(OFF_BLOCK_TEX + ((rowBase + z) << 1), (short) layer);
                        opaqueMask |= (1 << z);
                    }
                    if (innerYX && z >= 1 && z <= 16) {
                        int emit = (info >>> 16) & 15;
                        int sky = 0;
                        if (layer == 0) {
                            int topY = centerChunk.getHeight(Heightmap.Types.MOTION_BLOCKING, x - 1, z - 1);
                            if (wy >= topY) sky = 15;
                        }
                        if (emit > 0 || sky > 0) {
                            int r = emit;
                            int g = (emit * 3) >> 2;
                            int b = emit >> 2;
                            int packed = r | (g << 4) | (b << 8) | (sky << 12);
                            int cidx = ((y - 1) << 8) | ((z - 1) << 4) | (x - 1);
                            SEC_BUF.putShort(OFF_LIGHT_CELLS + (cidx << 1), (short) packed);
                        }
                    }
                }
                if (opaqueMask != 0) {
                    SEC_BUF.putInt(OFF_OPAQUE_X + ((y * 18 + x) << 2), opaqueMask);
                }
            }
        }

        return VoxelFlowNative.worldMeshAndUpload(sx, sy, sz, SEC_BUF);
    }
}
