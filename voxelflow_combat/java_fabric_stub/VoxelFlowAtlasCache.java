package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.NativeImage;
import com.voxelflow.fabric.mixin.SpriteContentsAccessor;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.ItemBlockRenderTypes;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.texture.SpriteContents;
import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.core.BlockPos;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.RenderShape;
import net.minecraft.world.level.block.state.BlockState;
import org.lwjgl.system.MemoryUtil;

import java.nio.ByteBuffer;
import java.util.HashMap;
import java.util.IdentityHashMap;
import java.util.Map;

public final class VoxelFlowAtlasCache {
    private static final Map<ResourceLocation, Integer> BLOCK_SPRITE_LAYERS = new HashMap<>();
    private static final IdentityHashMap<BlockState, Integer> STATE_LAYER_CACHE = new IdentityHashMap<>();
    private static boolean atlasReady = false;

    private VoxelFlowAtlasCache() {}

    @SuppressWarnings("deprecation")
    public static int getLayerForState(BlockState state) {
        if (!atlasReady || state == null || state.isAir()) return 0;
        Integer cached = STATE_LAYER_CACHE.get(state);
        if (cached != null) return cached;

        int res = 0;
        if (state.getRenderShape() == RenderShape.MODEL && state.isSolidRender(EmptyBlockGetter.INSTANCE, BlockPos.ZERO) && ItemBlockRenderTypes.getChunkRenderType(state) == RenderType.solid()) {
            TextureAtlasSprite sprite = Minecraft.getInstance()
                    .getBlockRenderer()
                    .getBlockModelShaper()
                    .getParticleIcon(state);
            if (sprite != null) {
                Integer layer = BLOCK_SPRITE_LAYERS.get(sprite.contents().name());
                if (layer != null) {
                    res = (layer + 1) | ((state.getLightEmission() & 15) << 16);
                }
            }
        }
        if (res == 0) {
            int emit = state.getLightEmission() & 15;
            if (emit > 0) res = emit << 16;
        }
        STATE_LAYER_CACHE.put(state, res);
        return res;
    }

    public static int getLayerByName(String path, int fallback) {
        Integer v = BLOCK_SPRITE_LAYERS.get(ResourceLocation.withDefaultNamespace(path));
        return (v != null) ? v : fallback;
    }

    public static void onBlockAtlasUpload(SpriteLoader.Preparations prep) {
        Map<ResourceLocation, TextureAtlasSprite> regions = prep.regions();
        int total = regions.size();
        int maxLayers = Math.min(2048, Math.max(64, total + 1));

        if (VoxelFlowNative.glInitWorldRenderer(4194304, 8192, 16, maxLayers) != 0) {
            return;
        }

        BLOCK_SPRITE_LAYERS.clear();
        STATE_LAYER_CACHE.clear();
        VoxelFlowNative.worldReset();

        ByteBuffer rgba = MemoryUtil.memAlloc(16 * 16 * 4);
        int layer = 0;
        try {
            for (Map.Entry<ResourceLocation, TextureAtlasSprite> e : regions.entrySet()) {
                if (layer >= maxLayers) break;
                SpriteContents contents = e.getValue().contents();
                if (contents.width() == 16 && contents.height() == 16) {
                    NativeImage img = ((SpriteContentsAccessor) (Object) contents).voxelflow$getOriginalImage();
                    rgba.clear();
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int abgr = img.getPixelRGBA(x, y);
                            rgba.put((byte) (abgr & 0xFF));
                            rgba.put((byte) ((abgr >> 8) & 0xFF));
                            rgba.put((byte) ((abgr >> 16) & 0xFF));
                            rgba.put((byte) ((abgr >> 24) & 0xFF));
                        }
                    }
                    rgba.flip();
                    VoxelFlowNative.glUploadSpriteBC1(layer, rgba, 16, 16);
                    BLOCK_SPRITE_LAYERS.put(e.getKey(), layer);
                    layer++;
                }
            }
            atlasReady = (layer > 0);
            System.out.println("[VoxelFlow][GL46] Compressed " + layer + " 16x16 block sprites to BC1 (8:1 VRAM savings!)");
        } finally {
            MemoryUtil.memFree(rgba);
        }
    }
}
