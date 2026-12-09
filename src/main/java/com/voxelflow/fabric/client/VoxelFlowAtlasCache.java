package com.voxelflow.fabric.client;

import net.minecraft.client.renderer.texture.SpriteContents;
import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlasSprite;
import net.minecraft.resources.Identifier;

import java.util.HashMap;
import java.util.Map;

/**
 * Tracks vanilla resource-pack readiness so VoxelFlowLoop waits until
 * ResourceManager has loaded block/item/entity PNGs before booting Vulkan.
 * Pure metadata — zero OpenGL calls.
 */
public final class VoxelFlowAtlasCache {
    private static final Map<Identifier, Integer> BLOCK_SPRITE_LAYERS = new HashMap<>();
    private static volatile boolean atlasReady = false;

    private VoxelFlowAtlasCache() {}

    public static boolean isAtlasReady() {
        return atlasReady;
    }

    public static int getLayerByName(String path, int fallback) {
        Integer v = BLOCK_SPRITE_LAYERS.get(Identifier.withDefaultNamespace(path));
        return (v != null) ? v : fallback;
    }

    public static void onBlockAtlasUpload(SpriteLoader.Preparations prep) {
        Map<Identifier, TextureAtlasSprite> regions = prep.regions();
        BLOCK_SPRITE_LAYERS.clear();
        int layer = 0;
        for (Map.Entry<Identifier, TextureAtlasSprite> e : regions.entrySet()) {
            if (layer >= 2048) break;
            SpriteContents contents = e.getValue().contents();
            if (contents.width() == 16 && contents.height() == 16) {
                BLOCK_SPRITE_LAYERS.put(e.getKey(), layer++);
            }
        }
        atlasReady = (layer > 0);
        System.out.println("[VoxelFlow][VK] Vanilla resource atlas ready (" + layer + " 16x16 sprites indexed)");
    }
}
