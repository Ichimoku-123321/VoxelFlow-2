package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.NativeImage;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.resources.Identifier;
import net.minecraft.server.packs.resources.Resource;
import net.minecraft.server.packs.resources.ResourceManager;

import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.Optional;

/**
 * Extracts vanilla Minecraft PNG assets from ResourceManager and uploads
 * them directly to the Vulkan 1.3 2D texture array and UI icon cache.
 */
public final class VoxelFlowTextures {
    private VoxelFlowTextures() {}

    private static boolean uploadSingleBlock16(ResourceManager rm, String path, int layer) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    int sampleH = (h > w && w > 0) ? w : h;
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int argb = img.getPixel((x * w) / 16, (y * sampleH) / 16);
                            buf.put((byte) ((argb >> 16) & 0xFF));
                            buf.put((byte) ((argb >> 8) & 0xFF));
                            buf.put((byte) (argb & 0xFF));
                            buf.put((byte) ((argb >> 24) & 0xFF));
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    private static void uploadFluidStrip16(ResourceManager rm, String path,
                                           int baseLayer, int uiLayer, int numFrames,
                                           float rt, float gt, float bt) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isEmpty()) {
                System.out.println("[VoxelFlow][Fluid] MISSING resource: " + path);
                return;
            }
            try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                int w = Math.max(1, img.getWidth());
                int h = Math.max(1, img.getHeight());
                int frameH = Math.min(w, h);
                int totalFrames = Math.max(1, h / frameH);
                ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                for (int f = 0; f < numFrames; f++) {
                    int srcFrame = (f * totalFrames) / numFrames;
                    int y0 = srcFrame * frameH;
                    buf.clear();
                    for (int y = 0; y < 16; y++) {
                        int sy = Math.min(h - 1, y0 + (y * frameH) / 16);
                        for (int x = 0; x < 16; x++) {
                            int sx = (x * w) / 16;
                            int argb = img.getPixel(sx, sy);
                            int r = Math.min(255, (int) (((argb >> 16) & 0xFF) * rt));
                            int g = Math.min(255, (int) (((argb >> 8)  & 0xFF) * gt));
                            int b = Math.min(255, (int) ((argb & 0xFF)         * bt));
                            buf.put((byte) r);
                            buf.put((byte) g);
                            buf.put((byte) b);
                            buf.put((byte) 255);
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(baseLayer + f, buf, 16, 16);
                    if (f == 0 && uiLayer >= 0 && uiLayer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.vkUploadSpriteRgba(uiLayer, buf, 16, 16);
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(uiLayer, buf);
                    }
                }
                System.out.println("[VoxelFlow][Fluid] Uploaded " + numFrames + " frames from " + path + " (" + w + "x" + h + ") -> layers " + baseLayer + ".." + (baseLayer + numFrames - 1));
            }
        } catch (Throwable t) {
            System.out.println("[VoxelFlow][Fluid] Failed " + path + ": " + t);
        }
    }

    private static boolean uploadEntitySubRect16(ResourceManager rm, String path,
                                                 int rx, int ry, int rw, int rh,
                                                 int layer, String fallbackBlockPath) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    int w = Math.max(1, img.getWidth());
                    int h = Math.max(1, img.getHeight());
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    for (int y = 0; y < 16; y++) {
                        int sy = Math.min(h - 1, ry + (y * rh) / 16);
                        for (int x = 0; x < 16; x++) {
                            int sx = Math.min(w - 1, rx + (x * rw) / 16);
                            int argb = img.getPixel(sx, sy);
                            buf.put((byte) ((argb >> 16) & 0xFF));
                            buf.put((byte) ((argb >> 8) & 0xFF));
                            buf.put((byte) (argb & 0xFF));
                            buf.put((byte) ((argb >> 24) & 0xFF));
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    /** Composites 5px lid strip (y=14..18) + 10px base strip (y=33..42) into 16x16 without transparent border bleed. */
    private static boolean uploadChestSideComposite16(ResourceManager rm, String path,
                                                      int rx, int layer, String fallbackBlockPath) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    int w = Math.max(1, img.getWidth());
                    int h = Math.max(1, img.getHeight());
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    for (int y = 0; y < 16; y++) {
                        int sy = (y < 5)
                            ? Math.min(h - 1, 14 + (y * 5) / 5)
                            : Math.min(h - 1, 33 + ((y - 5) * 10) / 11);
                        for (int x = 0; x < 16; x++) {
                            int sx = Math.min(w - 1, rx + (x * 14) / 16);
                            int argb = img.getPixel(sx, sy);
                            buf.put((byte) ((argb >> 16) & 0xFF));
                            buf.put((byte) ((argb >> 8) & 0xFF));
                            buf.put((byte) (argb & 0xFF));
                            buf.put((byte) 0xFF);
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    /** Uploads a 16x16 flora texture with independent world tint and UI icon tint (preserves alpha for cutouts). */
    private static boolean uploadFloraBlock16(ResourceManager rm, String path, int layer,
                                              float wR, float wG, float wB,
                                              float uR, float uG, float uB,
                                              boolean forceOpaque, String fallbackPath) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    int w = Math.max(1, img.getWidth());
                    int h = Math.max(1, img.getHeight());
                    int sampleH = Math.min(w, h);
                    ByteBuffer wBuf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    ByteBuffer uBuf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    for (int y = 0; y < 16; y++) {
                        int sy = Math.min(sampleH - 1, (y * sampleH) / 16);
                        for (int x = 0; x < 16; x++) {
                            int sx = Math.min(w - 1, (x * w) / 16);
                            int argb = img.getPixel(sx, sy);
                            int a = forceOpaque ? 255 : ((argb >> 24) & 0xFF);
                            int r = (argb >> 16) & 0xFF;
                            int g = (argb >> 8) & 0xFF;
                            int b = argb & 0xFF;
                            wBuf.put((byte) Math.min(255, Math.round(r * wR)));
                            wBuf.put((byte) Math.min(255, Math.round(g * wG)));
                            wBuf.put((byte) Math.min(255, Math.round(b * wB)));
                            wBuf.put((byte) a);
                            uBuf.put((byte) Math.min(255, Math.round(r * uR)));
                            uBuf.put((byte) Math.min(255, Math.round(g * uG)));
                            uBuf.put((byte) Math.min(255, Math.round(b * uB)));
                            uBuf.put((byte) a);
                        }
                    }
                    wBuf.flip();
                    uBuf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(layer, wBuf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        VoxelFlowNative.uiUploadIconTex(layer, uBuf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        if (fallbackPath != null && !fallbackPath.equals(path)) {
            return uploadFloraBlock16(rm, fallbackPath, layer, wR, wG, wB, uR, uG, uB, forceOpaque, null);
        }
        return false;
    }

    /** Composites 12px shulker lid side (y=16..27) + 4px base side (y=44..47) into 16x16 with zero transparent cutouts. */
    private static boolean uploadShulkerSideComposite16(ResourceManager rm, String path,
                                                        int layer, String fallbackBlockPath) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    int w = Math.max(1, img.getWidth());
                    int h = Math.max(1, img.getHeight());
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    for (int y = 0; y < 16; y++) {
                        int sy = (y < 12) ? Math.min(h - 1, 16 + y) : Math.min(h - 1, 44 + (y - 12));
                        for (int x = 0; x < 16; x++) {
                            int sx = Math.min(w - 1, x);
                            int argb = img.getPixel(sx, sy);
                            buf.put((byte) ((argb >> 16) & 0xFF));
                            buf.put((byte) ((argb >> 8) & 0xFF));
                            buf.put((byte) (argb & 0xFF));
                            buf.put((byte) 0xFF);
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.vkUploadSpriteRgba(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    public static void uploadMcBlockSprites(Minecraft mc) {
        ResourceManager rm = mc.getResourceManager();
        int n = VoxelFlowNative.stoneGetPantryTexCount();
        int ok = 0;
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                String p = VoxelFlowNative.stoneGetPantryTexPath(i);
                if (p != null && !p.isEmpty() && uploadSingleBlock16(rm, p, i)) ok++;
            }
        }
        /* Core pinned layers 0..14 */
        uploadSingleBlock16(rm, "textures/block/stone.png", 0);
        uploadSingleBlock16(rm, "textures/block/dirt.png", 1);
        uploadSingleBlock16(rm, "textures/block/cobblestone.png", 2);
        for (int i = 0; i < 10; i++) {
            uploadSingleBlock16(rm, "textures/block/destroy_stage_" + i + ".png", 3 + i);
        }
        uploadSingleBlock16(rm, "textures/block/sand.png", 13);
        uploadSingleBlock16(rm, "textures/block/glowstone.png", 14);

        /* 18 GRAVITY textures (layers 1000..1017) */
        String[] gravTex = {
            "red_sand", "gravel",
            "white_concrete_powder", "orange_concrete_powder", "magenta_concrete_powder",
            "light_blue_concrete_powder", "yellow_concrete_powder", "lime_concrete_powder",
            "pink_concrete_powder", "gray_concrete_powder", "light_gray_concrete_powder",
            "cyan_concrete_powder", "purple_concrete_powder", "blue_concrete_powder",
            "brown_concrete_powder", "green_concrete_powder", "red_concrete_powder",
            "black_concrete_powder"
        };
        for (int g = 0; g < gravTex.length; g++) {
            uploadSingleBlock16(rm, "textures/block/" + gravTex[g] + ".png", 1000 + g);
        }

        /* 16-frame animated fluid strips (layers 1024..1087) + UI icons (1020..1021) */
        uploadFluidStrip16(rm, "textures/block/water_still.png", 1024, 1020, 16, 0.24f, 0.50f, 0.95f);
        uploadFluidStrip16(rm, "textures/block/water_flow.png",  1040,   -1, 16, 0.24f, 0.50f, 0.95f);
        uploadFluidStrip16(rm, "textures/block/lava_still.png",  1056, 1021, 16, 1.00f, 1.00f, 1.00f);
        uploadFluidStrip16(rm, "textures/block/lava_flow.png",   1072,   -1, 16, 1.00f, 1.00f, 1.00f);

        /* 31 SHAPE textures (layers 1090..1120) */
        String[] shapeTex = {
            "oak_planks", "spruce_planks", "stone", "cobblestone", "stone_bricks", "bricks", "smooth_stone",
            "oak_planks", "spruce_planks", "stone", "cobblestone", "stone_bricks", "bricks", "quartz_block_side",
            "oak_planks", "spruce_planks", "nether_bricks",
            "cobblestone", "stone_bricks", "mossy_cobblestone",
            "white_wool", "red_wool", "blue_wool", "green_wool", "yellow_wool", "black_wool",
            "oak_trapdoor", "spruce_trapdoor", "iron_trapdoor",
            "glass", "iron_bars"
        };
        for (int s = 0; s < shapeTex.length; s++) {
            uploadSingleBlock16(rm, "textures/block/" + shapeTex[s] + ".png", 1090 + s);
        }

        /* 54 CONTAINER textures (layers 1125..1199) */
        String[] shulkerColors = {
            "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
            "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"
        };
        for (int c = 0; c < shulkerColors.length; c++) {
            String spath = "textures/entity/shulker/shulker_" + shulkerColors[c] + ".png";
            String sfb   = "textures/block/" + shulkerColors[c] + "_concrete.png";
            uploadShulkerSideComposite16(rm, spath, 1125 + c, sfb);
            uploadEntitySubRect16(rm, spath, 16, 0, 16, 16, 1181 + c, sfb);
        }
        uploadChestSideComposite16(rm, "textures/entity/chest/normal.png", 14, 1141, "textures/block/oak_planks.png");
        uploadChestSideComposite16(rm, "textures/entity/chest/normal.png",  0, 1142, "textures/block/oak_planks.png");
        uploadEntitySubRect16(rm, "textures/entity/chest/normal.png", 28,  0, 14, 14, 1143, "textures/block/oak_planks.png");
        uploadEntitySubRect16(rm, "textures/entity/chest/normal.png",  1,  1,  2,  4, 1179, "textures/block/iron_block.png");
        uploadChestSideComposite16(rm, "textures/entity/chest/ender.png",  14, 1144, "textures/block/obsidian.png");
        uploadChestSideComposite16(rm, "textures/entity/chest/ender.png",   0, 1145, "textures/block/obsidian.png");
        uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",  28,  0, 14, 14, 1146, "textures/block/obsidian.png");
        uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",   1,  1,  2,  4, 1180, "textures/block/gold_block.png");
        uploadSingleBlock16(rm, "textures/item/hopper.png", 1197);
        uploadEntitySubRect16(rm, "textures/entity/chest/normal.png", 14, 19, 14, 14, 1198, "textures/block/dark_oak_planks.png");
        uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",  14, 19, 14, 14, 1199, "textures/block/obsidian.png");

        String[] contBlockTex = {
            "barrel_top", "barrel_side", "barrel_bottom",
            "crafting_table_front", "crafting_table_side", "crafting_table_top",
            "furnace_front", "furnace_front_on", "furnace_side", "furnace_top",
            "blast_furnace_front", "blast_furnace_front_on", "blast_furnace_side", "blast_furnace_top",
            "smoker_front", "smoker_front_on", "smoker_side", "smoker_top",
            "stonecutter_side", "stonecutter_top", "stonecutter_bottom",
            "smithing_table_front", "smithing_table_side", "smithing_table_top",
            "brewing_stand_base", "brewing_stand",
            "beacon",
            "hopper_outside", "hopper_top",
            "dispenser_front", "furnace_side", "furnace_top"
        };
        for (int ct = 0; ct < contBlockTex.length; ct++) {
            uploadSingleBlock16(rm, "textures/block/" + contBlockTex[ct] + ".png", 1147 + ct);
        }

        /* 47 FLORA & tree textures (layers 1200..1246) */
        uploadFloraBlock16(rm, "textures/block/short_grass.png",       1200, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/grass.png");
        uploadFloraBlock16(rm, "textures/block/tall_grass_bottom.png", 1201, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/short_grass.png");
        uploadFloraBlock16(rm, "textures/block/tall_grass_top.png",    1202, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/short_grass.png");
        uploadFloraBlock16(rm, "textures/block/fern.png",              1203, 1.0f, 1.0f, 1.0f, 0.380f, 0.660f, 0.300f, false, "textures/block/short_grass.png");
        String[] floraPlainTex = {
            "dandelion", "poppy", "blue_orchid", "red_tulip", "oxeye_daisy", "cornflower", "lily_of_the_valley",
            "red_mushroom", "brown_mushroom"
        };
        for (int f = 0; f < floraPlainTex.length; f++) {
            uploadFloraBlock16(rm, "textures/block/" + floraPlainTex[f] + ".png", 1204 + f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/dandelion.png");
        }
        uploadFloraBlock16(rm, "textures/block/vine.png",              1213, 1.0f, 1.0f, 1.0f, 0.540f, 0.780f, 0.420f, false, "textures/block/short_grass.png");
        uploadFloraBlock16(rm, "textures/block/pale_hanging_moss.png", 1214, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/vine.png");
        uploadFloraBlock16(rm, "textures/block/firefly_bush.png",      1215, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/dandelion.png");
        uploadFloraBlock16(rm, "textures/block/farmland.png",          1216, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/dirt.png");
        uploadFloraBlock16(rm, "textures/block/farmland_moist.png",    1217, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/dirt.png");
        for (int st = 0; st < 8; st++) {
            uploadFloraBlock16(rm, "textures/block/wheat_stage" + st + ".png", 1218 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/wheat_stage7.png");
        }
        for (int st = 0; st < 4; st++) {
            uploadFloraBlock16(rm, "textures/block/carrots_stage" + st + ".png",  1226 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/carrots_stage3.png");
            uploadFloraBlock16(rm, "textures/block/potatoes_stage" + st + ".png", 1230 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/potatoes_stage3.png");
        }
        uploadFloraBlock16(rm, "textures/block/sugar_cane.png",        1234, 1.0f, 1.0f, 1.0f, 0.540f, 0.780f, 0.420f, false, "textures/block/short_grass.png");
        uploadFloraBlock16(rm, "textures/block/cactus_side.png",       1235, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/green_wool.png");
        uploadFloraBlock16(rm, "textures/block/cactus_top.png",        1236, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/green_wool.png");
        uploadFloraBlock16(rm, "textures/block/bamboo_stalk.png",      1237, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/sugar_cane.png");
        uploadFloraBlock16(rm, "textures/block/oak_sapling.png",       1238, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/short_grass.png");
        uploadFloraBlock16(rm, "textures/block/birch_sapling.png",     1239, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/oak_sapling.png");
        uploadFloraBlock16(rm, "textures/block/spruce_sapling.png",    1240, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/oak_sapling.png");
        uploadFloraBlock16(rm, "textures/block/oak_leaves.png",        1241, 0.420f, 0.710f, 0.271f, 0.420f, 0.710f, 0.271f, true, "textures/block/green_wool.png");
        uploadFloraBlock16(rm, "textures/block/birch_leaves.png",      1242, 0.502f, 0.655f, 0.333f, 0.502f, 0.655f, 0.333f, true, "textures/block/green_wool.png");
        uploadFloraBlock16(rm, "textures/block/spruce_leaves.png",     1243, 0.337f, 0.541f, 0.337f, 0.337f, 0.541f, 0.337f, true, "textures/block/green_wool.png");
        uploadFloraBlock16(rm, "textures/block/oak_log.png",           1244, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/oak_planks.png");
        uploadFloraBlock16(rm, "textures/block/birch_log.png",         1245, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/birch_planks.png");
        uploadFloraBlock16(rm, "textures/block/spruce_log.png",        1246, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/spruce_planks.png");

        /* 16 LIGHT textures (layers 1248..1263) */
        uploadFloraBlock16(rm, "textures/block/torch.png",                 1248, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/soul_torch.png",            1249, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/torch.png");
        uploadFloraBlock16(rm, "textures/block/redstone_torch.png",        1250, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/torch.png");
        uploadFloraBlock16(rm, "textures/block/lantern.png",               1251, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/soul_lantern.png",          1252, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/lantern.png");
        uploadFloraBlock16(rm, "textures/block/candle_lit.png",            1253, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/candle.png");
        uploadFloraBlock16(rm, "textures/block/campfire_log_lit.png",      1254, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/oak_log.png");
        uploadFloraBlock16(rm, "textures/block/campfire_fire.png",         1255, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/soul_campfire_fire.png",    1256, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/campfire_fire.png");
        uploadFloraBlock16(rm, "textures/block/sea_lantern.png",           1257, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/shroomlight.png",           1258, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/jack_o_lantern.png",        1259, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/redstone_lamp_on.png",      1260, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/ochre_froglight_side.png",  1261, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/verdant_froglight_side.png",1262, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        uploadFloraBlock16(rm, "textures/block/pumpkin_side.png",          1263, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/oak_planks.png");

        /* 12 FLUID_BUCKET textures (layers 1264..1275) */
        uploadFloraBlock16(rm, "textures/block/powder_snow.png",           1264, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/snow.png");
        String[] bucketItems = {
            "bucket", "water_bucket", "lava_bucket", "powder_snow_bucket", "milk_bucket",
            "cod_bucket", "salmon_bucket", "pufferfish_bucket", "tropical_fish_bucket", "axolotl_bucket", "tadpole_bucket"
        };
        for (int b = 0; b < bucketItems.length; b++) {
            uploadFloraBlock16(rm, "textures/item/" + bucketItems[b] + ".png", 1265 + b, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/item/bucket.png");
        }

        /* 7 TOOL_HARVEST base textures (layers 1280..1286) + 4x6 alloy templates */
        String[] toolBaseItems = {
            "wooden_pickaxe", "wooden_axe", "wooden_shovel", "wooden_hoe",
            "shears", "brush", "flint_and_steel"
        };
        for (int ti = 0; ti < toolBaseItems.length; ti++) {
            uploadFloraBlock16(rm, "textures/item/" + toolBaseItems[ti] + ".png", 1280 + ti, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/item/wooden_pickaxe.png");
        }
        String[] toolClasses = { "pickaxe", "axe", "shovel", "hoe" };
        String[] toolMats    = { "wooden", "iron", "diamond", "netherite", "stone", "golden" };
        int[]    toolSlots   = { -1, 0, 1, 2, 3, 5 };
        for (int c = 0; c < toolClasses.length; c++) {
            for (int m = 0; m < toolMats.length; m++) {
                try {
                    Optional<Resource> tres = rm.getResource(Identifier.withDefaultNamespace("textures/item/" + toolMats[m] + "_" + toolClasses[c] + ".png"));
                    if (tres.isPresent()) {
                        try (InputStream is = tres.get().open(); NativeImage img = NativeImage.read(is)) {
                            ByteBuffer tbuf = ByteBuffer.allocateDirect(16 * 16 * 4);
                            int w = img.getWidth(), h = img.getHeight();
                            for (int y = 0; y < 16; y++) {
                                for (int x = 0; x < 16; x++) {
                                    int argb = img.getPixel((x * w) / 16, (y * h) / 16);
                                    tbuf.put((byte) ((argb >> 16) & 0xFF));
                                    tbuf.put((byte) ((argb >> 8) & 0xFF));
                                    tbuf.put((byte) (argb & 0xFF));
                                    tbuf.put((byte) ((argb >> 24) & 0xFF));
                                }
                            }
                            tbuf.flip();
                            VoxelFlowNative.stoneUploadToolTemplate(c, toolSlots[m], tbuf);
                        }
                    }
                } catch (Throwable ignored) {}
            }
        }

        /* 36 REDSTONE textures (layers 1296..1331) */
        String[][] rsTex = {
            { "textures/item/redstone.png",                "textures/block/redstone_block.png" },
            { "textures/block/redstone_block.png",         "textures/block/stone.png" },
            { "textures/block/redstone_torch_off.png",     "textures/block/redstone_torch.png" },
            { "textures/block/redstone_torch.png",         "textures/block/torch.png" },
            { "textures/item/repeater.png",                "textures/block/repeater.png" },
            { "textures/block/repeater_on.png",            "textures/block/repeater.png" },
            { "textures/item/comparator.png",              "textures/block/comparator.png" },
            { "textures/block/comparator_on.png",          "textures/block/comparator.png" },
            { "textures/block/lever.png",                  "textures/block/oak_planks.png" },
            { "textures/block/stone.png",                  "textures/block/cobblestone.png" },
            { "textures/block/oak_planks.png",             "textures/block/oak_log.png" },
            { "textures/block/observer_front.png",         "textures/block/cobblestone.png" },
            { "textures/block/observer_back.png",          "textures/block/observer_front.png" },
            { "textures/block/observer_side.png",          "textures/block/cobblestone.png" },
            { "textures/block/piston_top.png",             "textures/block/oak_planks.png" },
            { "textures/block/piston_top_sticky.png",      "textures/block/piston_top.png" },
            { "textures/block/piston_side.png",            "textures/block/cobblestone.png" },
            { "textures/item/iron_door.png",               "textures/block/iron_door_top.png" },
            { "textures/block/tnt_side.png",               "textures/block/redstone_block.png" },
            { "textures/block/tnt_top.png",                "textures/block/tnt_side.png" },
            { "textures/block/daylight_detector_top.png",  "textures/block/oak_planks.png" },
            { "textures/block/target_side.png",            "textures/block/hay_block_side.png" },
            { "textures/block/tripwire_hook.png",          "textures/block/iron_block.png" },
            { "textures/block/note_block.png",             "textures/block/oak_planks.png" },
            { "textures/block/redstone_lamp.png",          "textures/block/glowstone.png" },
            { "textures/block/redstone_dust_dot.png",      "textures/block/redstone_block.png" },
            { "textures/block/redstone_dust_dot.png",      "textures/block/redstone_block.png" },
            { "textures/block/redstone_dust_line0.png",    "textures/block/redstone_block.png" },
            { "textures/block/redstone_dust_line0.png",    "textures/block/redstone_block.png" },
            { "textures/item/oak_door.png",                "textures/block/oak_door_top.png" },
            { "textures/block/iron_door_bottom.png",       "textures/block/iron_block.png" },
            { "textures/block/iron_door_top.png",          "textures/block/iron_block.png" },
            { "textures/block/oak_door_bottom.png",        "textures/block/oak_planks.png" },
            { "textures/block/oak_door_top.png",           "textures/block/oak_planks.png" },
            { "textures/block/repeater.png",               "textures/block/stone.png" },
            { "textures/block/comparator.png",             "textures/block/stone.png" }
        };
        for (int ri = 0; ri < rsTex.length; ri++) {
            boolean opaque = (ri == 1 || (ri >= 11 && ri <= 16) || ri == 18 || ri == 19 || ri == 20 || ri == 21 || ri == 23 || ri == 24 || ri == 30 || ri == 32);
            float tr = 1.0f, tg = 1.0f, tb = 1.0f;
            if (ri == 25 || ri == 27) { tr = 0.42f; tg = 0.02f; tb = 0.02f; }
            else if (ri == 26 || ri == 28) { tr = 1.00f; tg = 0.14f; tb = 0.04f; }
            uploadFloraBlock16(rm, rsTex[ri][0], 1296 + ri, tr, tg, tb, tr, tg, tb, opaque, rsTex[ri][1]);
        }
        System.out.println("[VoxelFlow][Pantry] Uploaded " + ok + "/" + n + " cube + 18 gravity + 31 shapes + 29 containers + 47 flora + 16 light + 12 buckets + 7 tools + 36 redstone (blocks=" + VoxelFlowNative.stoneGetBlockCount() + ")");
    }

    public static void uploadMcDirtBg(Minecraft mc) {
        try {
            ResourceManager rm = mc.getResourceManager();
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace("textures/block/dirt.png"));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int argb = img.getPixel((x * w) / 16, (y * h) / 16);
                            buf.put((byte) ((argb >> 16) & 0xFF));
                            buf.put((byte) ((argb >> 8) & 0xFF));
                            buf.put((byte) (argb & 0xFF));
                            buf.put((byte) ((argb >> 24) & 0xFF));
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.uiUploadDirtTex(buf);
                }
            }
        } catch (Throwable ignored) {
        }
    }

    public static void uploadMcSkyTextures(Minecraft mc) {
        try {
            ResourceManager rm = mc.getResourceManager();
            ByteBuffer sunBuf = null;
            ByteBuffer moonBuf = null;

            Optional<Resource> sunRes = rm.getResource(Identifier.withDefaultNamespace("textures/environment/sun.png"));
            if (sunRes.isPresent()) {
                try (InputStream is = sunRes.get().open(); NativeImage img = NativeImage.read(is)) {
                    sunBuf = ByteBuffer.allocateDirect(32 * 32 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    for (int y = 0; y < 32; y++) {
                        for (int x = 0; x < 32; x++) {
                            int argb = img.getPixel((x * w) / 32, (y * h) / 32);
                            sunBuf.put((byte) ((argb >> 16) & 0xFF));
                            sunBuf.put((byte) ((argb >> 8) & 0xFF));
                            sunBuf.put((byte) (argb & 0xFF));
                            sunBuf.put((byte) ((argb >> 24) & 0xFF));
                        }
                    }
                    sunBuf.flip();
                }
            }

            Optional<Resource> moonRes = rm.getResource(Identifier.withDefaultNamespace("textures/environment/moon_phases.png"));
            if (moonRes.isPresent()) {
                try (InputStream is = moonRes.get().open(); NativeImage img = NativeImage.read(is)) {
                    moonBuf = ByteBuffer.allocateDirect(32 * 32 * 4);
                    int cellW = Math.max(1, img.getWidth() / 4);
                    int cellH = Math.max(1, img.getHeight() / 2);
                    for (int y = 0; y < 32; y++) {
                        for (int x = 0; x < 32; x++) {
                            int argb = img.getPixel((x * cellW) / 32, (y * cellH) / 32);
                            moonBuf.put((byte) ((argb >> 16) & 0xFF));
                            moonBuf.put((byte) ((argb >> 8) & 0xFF));
                            moonBuf.put((byte) (argb & 0xFF));
                            moonBuf.put((byte) ((argb >> 24) & 0xFF));
                        }
                    }
                    moonBuf.flip();
                }
            }

            VoxelFlowNative.stoneUploadSkyTextures(sunBuf, moonBuf);
        } catch (Throwable ignored) {
        }
    }
}
