package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.NativeImage;
import com.voxelflow.fabric.mixin.SpriteContentsAccessor;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.renderer.texture.SpriteContents;
import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;
import net.minecraft.resources.Identifier;
import org.lwjgl.system.MemoryUtil;

import java.nio.ByteBuffer;
import java.util.HashMap;
import java.util.Map;

public final class VoxelFlowAtlasCache {
    private static final Map<Identifier, Integer> BLOCK_SPRITE_LAYERS = new HashMap<>();
    private static volatile boolean atlasReady = false;

    public static boolean isAtlasReady() { return atlasReady; }

    private VoxelFlowAtlasCache() {}

    public static int getLayerByName(String path, int fallback) {
        Integer v = BLOCK_SPRITE_LAYERS.get(Identifier.withDefaultNamespace(path));
        return (v != null) ? v : fallback;
    }

    public static void onBlockAtlasUpload(SpriteLoader.Preparations prep) {
        Map<Identifier, TextureAtlasSprite> regions = prep.regions();
        int total = regions.size();
        int maxLayers = Math.min(2048, Math.max(64, total + 1));

        if (VoxelFlowNative.glInitWorldRenderer(4194304, 8192, 16, maxLayers) != 0) {
            return;
        }

        BLOCK_SPRITE_LAYERS.clear();
        atlasReady = false;
        VoxelFlowNative.worldReset();

        ByteBuffer rgba = MemoryUtil.memAlloc(16 * 16 * 4);
        int layer = 0;
        try {
            for (Map.Entry<Identifier, TextureAtlasSprite> e : regions.entrySet()) {
                if (layer >= maxLayers) break;
                SpriteContents contents = e.getValue().contents();
                if (contents.width() == 16 && contents.height() == 16) {
                    NativeImage img = ((SpriteContentsAccessor) (Object) contents).voxelflow$getOriginalImage();
                    rgba.clear();
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int argb = img.getPixel(x, y);
                            rgba.put((byte) ((argb >> 16) & 0xFF));
                            rgba.put((byte) ((argb >> 8) & 0xFF));
                            rgba.put((byte) (argb & 0xFF));
                            rgba.put((byte) ((argb >> 24) & 0xFF));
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
