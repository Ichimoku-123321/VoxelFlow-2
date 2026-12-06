package com.voxelflow.neoforge.client;

import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.vertex.PoseStack;
import com.mojang.blaze3d.vertex.VertexConsumer;
import com.mojang.math.Axis;
import com.voxelflow.nativebridge.VoxelFlowNative;
import com.voxelflow.neoforge.VoxelFlowMod;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.RenderType;
import net.minecraft.client.renderer.texture.DynamicTexture;
import net.minecraft.core.component.DataComponents;
import net.minecraft.nbt.CompoundTag;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.world.item.ItemDisplayContext;
import net.minecraft.world.item.ItemStack;
import net.minecraft.world.item.component.CustomData;
import org.joml.Matrix4f;
import org.joml.Quaternionf;
import org.lwjgl.glfw.GLFW;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class VoxelFlowAdminScreen extends Screen {
    private static final String[] CLASSES = { "Меч", "Щит", "Копьё", "Топор", "Катана", "Молот" };
    private static final String[] CLASS_RULES = {
            "Эталон: 1 сектор атаки и 1 сектор блока",
            "3 сектора блока и атаки, блок не спадает в замахе",
            "2 зоны: остриё и древко вплотную (x0.35 урон, x2 стамина)",
            "Взаимный запрет на парирование (ни им, ни его)",
            "Инвертированный блок на 3 сектора (закрывает тыл)",
            "6 слотов артефактов; кривой блок отключён в обе стороны"
    };
    private static final String[] ORES = {
            "Железо (Урон)",
            "Алмаз (Скорость)",
            "Незерит (Прочность)",
            "Камень (Блок/Стамина)",
            "Серебро (По демонам)",
            "Золото (Сила артеф.)",
            "Лазурит (Мана артеф.)"
    };

    private static final char[] COLOR_CODES = { 'f', '7', '8', 'c', '6', 'e', 'a', 'b', '9', '5', 'd', '4' };
    private static final int[]  COLOR_HEX   = {
            0xFFFFFFFF, 0xFFAAAAAA, 0xFF555555, 0xFFFF5555,
            0xFFFFAA00, 0xFFFFFF55, 0xFF55FF55, 0xFF55FFFF,
            0xFF5555FF, 0xFFAA00AA, 0xFFFF55FF, 0xFFAA0000
    };
    private static final String[] STYLE_CODES = { "l", "o", "n", "m", "k", "r" };
    private static final String[] STYLE_LABELS = { "Ж", "К", "П", "З", "§k?", "Сбр" };

    private static final int MAX_QUADS = 16384;

    private int activeTab = 0; /* 0 = Melee Forge, 3 = Pose Engine */
    private int selectedBone = 2; /* 0=Torso, 1=Head, 2=ArmR, 3=ArmL, 4=LegR, 5=LegL */
    private static final String[] BONE_NAMES = { "Торс", "Голова", "Пр. рука", "Лев. рука", "Пр. нога", "Лев. нога" };
    private static final String[] POSE_PARAM_NAMES = {
            "Поворот X (deg)", "Поворот Y (deg)", "Поворот Z (deg)",
            "Скольж. U (<=38.2%)", "Скольж. V (<=38.2%)", "Длина s_y (V=1)"
    };
    private final ByteBuffer boneCtrlBuf = ByteBuffer.allocateDirect(24).order(ByteOrder.LITTLE_ENDIAN);
    private final ByteBuffer poseOutBuf  = ByteBuffer.allocateDirect(6 * 10 * 4).order(ByteOrder.LITTLE_ENDIAN);
    private final float[] boneParams = new float[6];

    private int selectedClass = 0;
    private final int[] ores  = new int[7];
    private int existingId    = -1;
    private String customName = "";
    private boolean editingName = false;

    private final ByteBuffer previewBuf = VoxelFlowNative.allocStateBuffer();
    private final ByteBuffer quadsBuf   = ByteBuffer.allocateDirect(MAX_QUADS * 8).order(ByteOrder.LITTLE_ENDIAN);
    private final ByteBuffer iconBuf    = ByteBuffer.allocateDirect(64 * 64 * 4).order(ByteOrder.LITTLE_ENDIAN);
    private int bakedQuadCount = 0;

    private DynamicTexture iconTex;
    private ResourceLocation iconLoc;
    private float rotYaw = 35.0f;

    public VoxelFlowAdminScreen() {
        super(Component.literal("VoxelFlow Dev Console"));
        Minecraft mc = Minecraft.getInstance();
        iconTex = new DynamicTexture(64, 64, true);
        iconLoc = ResourceLocation.fromNamespaceAndPath(VoxelFlowMod.MOD_ID, "dev_sword_icon");
        mc.getTextureManager().register(iconLoc, iconTex);
        syncLocalPreview();
        syncPoseFromC11();
    }

    private void syncPoseFromC11() {
        VoxelFlowNative.getBoneCtrl(selectedBone, boneCtrlBuf);
        for (int i = 0; i < 6; i++) boneParams[i] = boneCtrlBuf.getFloat(i * 4);
        VoxelFlowNative.evalPlayerPose(poseOutBuf);
    }

    private void adjustBoneParam(int paramIdx, float delta) {
        boneParams[paramIdx] += delta;
        VoxelFlowNative.setBoneCtrl(selectedBone,
                boneParams[0], boneParams[1], boneParams[2],
                boneParams[3], boneParams[4], boneParams[5]);
        syncPoseFromC11();
    }

    private int oreSum() {
        int s = 0;
        for (int v : ores) s += v;
        return s;
    }

    private void addOre(int idx, int delta) {
        int cur = ores[idx];
        int sum = oreSum();
        int next = cur + delta;
        if (next < 0) next = 0;
        if (sum - cur + next > 256) next = 256 - (sum - cur);
        ores[idx] = next;
        syncLocalPreview();
    }

    private List<Integer> packOresList() {
        List<Integer> list = new ArrayList<>(7);
        for (int i = 0; i < 7; i++) list.add(ores[i]);
        return list;
    }

    private void syncLocalPreview() {
        int previewIdx = (existingId >= 0) ? existingId : 15;
        VoxelFlowNative.forgeWeapon(selectedClass, ores, previewIdx);
        VoxelFlowNative.readWeaponSpec(previewIdx, previewBuf);
        bakedQuadCount = VoxelFlowNative.bakeSwordSurface(selectedClass, ores, quadsBuf, MAX_QUADS, iconBuf);

        NativeImage img = iconTex.getPixels();
        if (img != null) {
            for (int y = 0; y < 64; y++) {
                for (int x = 0; x < 64; x++) {
                    img.setPixelRGBA(x, y, iconBuf.getInt((y * 64 + x) * 4));
                }
            }
            iconTex.upload();
        }
    }

    private void drawBox(GuiGraphics gg, int x, int y, int w, int h, int bg, int border, String label, int textCol) {
        gg.fill(x, y, x + w, y + h, bg);
        gg.fill(x, y, x + w, y + 1, border);
        gg.fill(x, y + h - 1, x + w, y + h, border);
        gg.fill(x, y, x + 1, y + h, border);
        gg.fill(x + w - 1, y, x + w, y + h, border);
        if (label != null) gg.drawCenteredString(font, label, x + w / 2, y + (h - 8) / 2, textCol);
    }

    private static boolean hit(double mx, double my, int x, int y, int w, int h) {
        return mx >= x && mx < x + w && my >= y && my < y + h;
    }

    private void renderBaked3DModel(GuiGraphics gg, int centerX, int centerY, float scale) {
        if (bakedQuadCount <= 0) return;

        PoseStack ps = gg.pose();
        ps.pushPose();
        ps.translate(centerX, centerY, 200.0f);
        ps.scale(scale, -scale, scale);
        ps.mulPose(Axis.XP.rotationDegrees(18.0f));
        ps.mulPose(Axis.YP.rotationDegrees(rotYaw));

        com.mojang.blaze3d.systems.RenderSystem.enableDepthTest();
        com.mojang.blaze3d.systems.RenderSystem.disableCull();
        com.mojang.blaze3d.systems.RenderSystem.setShader(net.minecraft.client.renderer.GameRenderer::getPositionColorShader);

        Matrix4f mat = ps.last().pose();
        com.mojang.blaze3d.vertex.BufferBuilder bb = com.mojang.blaze3d.vertex.Tesselator.getInstance()
                .begin(com.mojang.blaze3d.vertex.VertexFormat.Mode.QUADS, com.mojang.blaze3d.vertex.DefaultVertexFormat.POSITION_COLOR);

        float yCenter = (selectedClass == 2) ? 128.0f : 64.0f;
        float zCenter = (selectedClass == 5) ? 15.5f : 7.5f;
        for (int i = 0; i < bakedQuadCount; i++) {
            int off = i * 8;
            float x = (quadsBuf.get(off) & 0xFF) - 31.5f;
            float y = (quadsBuf.get(off + 1) & 0xFF) - yCenter;
            float z = (quadsBuf.get(off + 2) & 0xFF) - zCenter;
            int face = quadsBuf.get(off + 5) & 0xFF;
            int material = quadsBuf.get(off + 6) & 0xFF;
            int shade = quadsBuf.get(off + 7) & 0xFF;

            int faceDim = (face == 0 || face == 1) ? 210 : ((face == 2 || face == 3) ? 245 : 230);
            int rgba = VoxelFlowNative.getOreColor(material, (shade * faceDim) >> 8);
            int r = rgba & 0xFF;
            int g = (rgba >> 8) & 0xFF;
            int b = (rgba >> 16) & 0xFF;

            float x0 = x, x1 = x + 1.0f, y0 = y, y1 = y + 1.0f, z0 = z, z1 = z + 1.0f;
            switch (face) {
                case 0 -> { bb.addVertex(mat, x1, y0, z0).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z0).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z1).setColor(r, g, b, 255); bb.addVertex(mat, x1, y0, z1).setColor(r, g, b, 255); }
                case 1 -> { bb.addVertex(mat, x0, y0, z1).setColor(r, g, b, 255); bb.addVertex(mat, x0, y1, z1).setColor(r, g, b, 255); bb.addVertex(mat, x0, y1, z0).setColor(r, g, b, 255); bb.addVertex(mat, x0, y0, z0).setColor(r, g, b, 255); }
                case 2 -> { bb.addVertex(mat, x0, y1, z1).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z1).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z0).setColor(r, g, b, 255); bb.addVertex(mat, x0, y1, z0).setColor(r, g, b, 255); }
                case 3 -> { bb.addVertex(mat, x0, y0, z0).setColor(r, g, b, 255); bb.addVertex(mat, x1, y0, z0).setColor(r, g, b, 255); bb.addVertex(mat, x1, y0, z1).setColor(r, g, b, 255); bb.addVertex(mat, x0, y0, z1).setColor(r, g, b, 255); }
                case 4 -> { bb.addVertex(mat, x0, y0, z1).setColor(r, g, b, 255); bb.addVertex(mat, x1, y0, z1).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z1).setColor(r, g, b, 255); bb.addVertex(mat, x0, y1, z1).setColor(r, g, b, 255); }
                case 5 -> { bb.addVertex(mat, x1, y0, z0).setColor(r, g, b, 255); bb.addVertex(mat, x0, y0, z0).setColor(r, g, b, 255); bb.addVertex(mat, x0, y1, z0).setColor(r, g, b, 255); bb.addVertex(mat, x1, y1, z0).setColor(r, g, b, 255); }
            }
        }

        com.mojang.blaze3d.vertex.BufferUploader.drawWithShader(bb.buildOrThrow());
        com.mojang.blaze3d.systems.RenderSystem.enableCull();
        com.mojang.blaze3d.systems.RenderSystem.disableDepthTest();
        ps.popPose();
    }


    private void renderPosePuppet3D(GuiGraphics gg, int centerX, int centerY, float scale) {
        PoseStack ps = gg.pose();
        ps.pushPose();
        ps.translate(centerX, centerY, 200.0f);
        ps.scale(scale, -scale, scale);
        ps.mulPose(Axis.XP.rotationDegrees(14.0f));
        ps.mulPose(Axis.YP.rotationDegrees(rotYaw));
        ps.translate(0.0f, -1.10f, 0.0f);

        com.mojang.blaze3d.systems.RenderSystem.enableDepthTest();
        com.mojang.blaze3d.systems.RenderSystem.setShader(net.minecraft.client.renderer.GameRenderer::getPositionColorShader);

        final float[] hx = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
        final float[] hy = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
        final float[] hz = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

        for (int b = 0; b < 6; b++) {
            int off = b * 40;
            float px = poseOutBuf.getFloat(off);
            float py = poseOutBuf.getFloat(off + 4);
            float pz = poseOutBuf.getFloat(off + 8);
            float qx = poseOutBuf.getFloat(off + 12);
            float qy = poseOutBuf.getFloat(off + 16);
            float qz = poseOutBuf.getFloat(off + 20);
            float qw = poseOutBuf.getFloat(off + 24);
            float sx = poseOutBuf.getFloat(off + 28);
            float sy = poseOutBuf.getFloat(off + 32);
            float sz = poseOutBuf.getFloat(off + 36);

            ps.pushPose();
            ps.translate(px, py, pz);
            ps.mulPose(new Quaternionf(qx, qy, qz, qw));
            ps.scale(sx, sy, sz);
            int col = (b == selectedBone) ? 0xFFD4AF37 : (b == 1 ? 0xFFD9B296 : 0xFF4D6282);
            VoxelFlowPlayerRenderer.drawShadedBox(ps.last().pose(), hx[b], hy[b], hz[b], col);
            ps.popPose();
        }

        /* Draw 8 torso-centered rays for future combat alignment */
        float tx = poseOutBuf.getFloat(0);
        float ty = poseOutBuf.getFloat(4);
        float tz = poseOutBuf.getFloat(8);
        Matrix4f rmat = ps.last().pose();
        com.mojang.blaze3d.vertex.BufferBuilder rbb = com.mojang.blaze3d.vertex.Tesselator.getInstance()
                .begin(com.mojang.blaze3d.vertex.VertexFormat.Mode.DEBUG_LINES, com.mojang.blaze3d.vertex.DefaultVertexFormat.POSITION_COLOR);
        for (int r = 0; r < 8; r++) {
            double ang = r * (Math.PI / 4.0);
            float rx = (float) Math.sin(ang) * 0.85f;
            float rz = (float) Math.cos(ang) * 0.85f;
            int cr = (r == 0) ? 255 : 90;
            int cg = (r == 0) ? 215 : 220;
            int cb = (r == 0) ? 70  : 255;
            rbb.addVertex(rmat, tx, ty, tz).setColor(cr, cg, cb, 255);
            rbb.addVertex(rmat, tx + rx, ty, tz + rz).setColor(cr, cg, cb, 255);
        }
        com.mojang.blaze3d.vertex.BufferUploader.drawWithShader(rbb.buildOrThrow());

        com.mojang.blaze3d.systems.RenderSystem.disableDepthTest();
        ps.popPose();
    }

    @Override
    public void renderBackground(GuiGraphics gg, int mouseX, int mouseY, float partialTick) {}

    @Override
    public void render(GuiGraphics gg, int mouseX, int mouseY, float partialTick) {
        rotYaw = (rotYaw + partialTick * 1.6f) % 360.0f;

        gg.fill(0, 0, width, height, 0xC80D0E12);
        gg.drawString(font, "VoxelFlow Dev Console [~]  |  Режим: " + (existingId >= 0 ? "Редактирование" : "Новый предмет"), 16, 12, 0xFFD4AF37);

        int startX = 16, startY = 34, leftW = 135;
        drawBox(gg, startX, startY,      leftW, 20, activeTab == 0 ? 0xFF58111A : 0xFF181A22, activeTab == 0 ? 0xFFD4AF37 : 0xFF555555, (activeTab == 0 ? "> " : "") + "Ближнее оружие", 0xFFFFFFFF);
        drawBox(gg, startX, startY + 24, leftW, 20, 0xFF181A22, 0xFF555555, "Дальнее [скоро]", 0xFF888888);
        drawBox(gg, startX, startY + 48, leftW, 20, 0xFF181A22, 0xFF555555, "Артефакты [скоро]", 0xFF888888);
        drawBox(gg, startX, startY + 72, leftW, 20, activeTab == 3 ? 0xFF58111A : 0xFF181A22, activeTab == 3 ? 0xFFD4AF37 : 0xFF7CE8A6, (activeTab == 3 ? "> " : "") + "Движок Поз", 0xFFFFFFFF);
        drawBox(gg, startX, startY + 104, leftW, 20, 0xFF1A2A22, 0xFF7CE8A6, "Спавн бойца", 0xFFFFFFFF);
        drawBox(gg, startX, startY + 128, leftW, 20, 0xFF2A181C, 0xFFFF7070, "Убрать бойцов", 0xFFFFFFFF);
        boolean bOn = VoxelFlowNative.renderBenchIsEnabled();
        drawBox(gg, startX, startY + 156, leftW, 20, bOn ? 0xFF58111A : 0xFF1A1C24, bOn ? 0xFFD4AF37 : 0xFF55A0FF, bOn ? "Тест Рендера [ON]" : "Тест Рендера", 0xFFFFFFFF);

        int cx = startX + leftW + 14;
        if (activeTab == 3) {
            renderPoseEditorTab(gg, cx, startY);
            return;
        }
        for (int i = 0; i < CLASSES.length; i++) {
            int bx = cx + (i % 3) * 78;
            int by = startY + (i / 3) * 24;
            boolean active = (i == selectedClass);
            drawBox(gg, bx, by, 74, 20, active ? 0xFF58111A : 0xFF1A1C24, active ? 0xFFD4AF37 : 0xFF4A4E5A, CLASSES[i], 0xFFFFFFFF);
        }

        gg.drawString(font, "Класс: " + CLASSES[selectedClass] + " — " + CLASS_RULES[selectedClass], cx, startY + 52, 0xFFE6E6E6);
        gg.drawString(font, "Бюджет руды: " + oreSum() + " / 256", cx + 310, startY + 4, 0xFF7CE8A6);

        int oy = startY + 68;
        for (int i = 0; i < 7; i++) {
            int y = oy + i * 24;
            gg.drawString(font, ORES[i], cx, y + 6, 0xFFD0D0D0);
            drawBox(gg, cx + 152, y, 28, 20, 0xFF1A1C24, 0xFF5A5E6A, "-10", 0xFFFFFFFF);
            drawBox(gg, cx + 182, y, 24, 20, 0xFF1A1C24, 0xFF5A5E6A, "-1",  0xFFFFFFFF);
            gg.drawCenteredString(font, String.valueOf(ores[i]), cx + 223, y + 6, 0xFFFFFFFF);
            drawBox(gg, cx + 240, y, 24, 20, 0xFF1A1C24, 0xFF5A5E6A, "+1",  0xFFFFFFFF);
            drawBox(gg, cx + 266, y, 28, 20, 0xFF1A1C24, 0xFF5A5E6A, "+10", 0xFFFFFFFF);
        }

        /* Name editor + Minecraft formatting palette */
        int ny = oy + 7 * 24 + 4;
        String shownName = customName.isEmpty() ? CLASSES[selectedClass] : customName;
        drawBox(gg, cx, ny, 294, 20, 0xFF12141B, editingName ? 0xFFD4AF37 : 0xFF5A5E6A, null, 0);
        gg.drawString(font, shownName + (editingName ? "_" : ""), cx + 6, ny + 6, 0xFFFFFFFF);

        int pyPal = ny + 23;
        for (int i = 0; i < COLOR_CODES.length; i++) {
            drawBox(gg, cx + i * 14, pyPal, 12, 12, COLOR_HEX[i], 0xFF222222, null, 0);
        }
        for (int i = 0; i < STYLE_CODES.length; i++) {
            drawBox(gg, cx + 174 + i * 20, pyPal, 18, 12, 0xFF1A1C24, 0xFF6A6E7A, STYLE_LABELS[i], 0xFFFFFFFF);
        }

        String btnLabel = "Создать в C11-слот";
        drawBox(gg, cx, pyPal + 16, (existingId >= 0) ? 200 : 294, 22, 0xFF58111A, 0xFFD4AF37, btnLabel, 0xFFFFFFFF);


        int px = cx + 310, py = oy;
        drawBox(gg, px - 8, py - 8, 195, 102, 0xD014161D, 0xFFD4AF37, null, 0);
        float dmg   = previewBuf.getFloat(0);
        float range = previewBuf.getFloat(4);
        float cost  = previewBuf.getFloat(8);
        float silv  = previewBuf.getFloat(12);
        float artP  = previewBuf.getFloat(16);
        float manaE = previewBuf.getFloat(20);
        int wndDur  = previewBuf.getInt(24);
        int windup  = wndDur & 0xFFFF;
        int dur     = (wndDur >>> 16) & 0xFFFF;
        int slots   = (previewBuf.getInt(28) >>> 8) & 0xFF;

        gg.drawString(font, "=== C11 Статы ===", px, py, 0xFFD4AF37);
        gg.drawString(font, String.format("Урон: %.1f | Замах: %d", dmg, windup), px, py + 16, 0xFFFFFFFF);
        gg.drawString(font, String.format("Прочность: %d | Блок: +%.1f", dur, cost), px, py + 30, 0xFFFFFFFF);
        gg.drawString(font, String.format("Демоны: x%.2f | Артеф: x%.2f", silv, artP), px, py + 44, 0xFFFFFFFF);
        gg.drawString(font, String.format("Мана: x%.2f | Слоты: %d", manaE, slots), px, py + 58, 0xFFFFFFFF);
        gg.drawString(font, String.format("Дальн: %.1f | Quads: %d", range, bakedQuadCount), px, py + 72, 0xFFA0C8FF);

        drawBox(gg, px - 8, py + 102, 72, 72, 0xFF101218, 0xFFD4AF37, null, 0);
        gg.blit(iconLoc, px - 4, py + 106, 0, 0, 64, 64, 64, 64);

        drawBox(gg, px + 72, py + 102, 115, 115, 0xFF101218, 0xFFD4AF37, null, 0);
        float previewScale = (selectedClass == 2) ? 0.40f : 0.85f;
        renderBaked3DModel(gg, px + 130, py + 160, previewScale);
    }


    private void renderPoseEditorTab(GuiGraphics gg, int cx, int startY) {
        int animMode = VoxelFlowNative.getAnimMode();
        drawBox(gg, cx,       startY, 96, 20, animMode == 0 ? 0xFF1A3A28 : 0xFF1A1C24, animMode == 0 ? 0xFF7CE8A6 : 0xFF5A5E6A, animMode == 0 ? "Режим: Живой" : "Режим: Ручной", 0xFFFFFFFF);
        drawBox(gg, cx + 102, startY, 84, 20, 0xFF1A2A22, 0xFF7CE8A6, "A-поза", 0xFFFFFFFF);
        drawBox(gg, cx + 192, startY, 84, 20, 0xFF1A2A22, 0xFF7CE8A6, "T-поза", 0xFFFFFFFF);

        for (int i = 0; i < 6; i++) {
            int bx = cx + (i % 3) * 98;
            int by = startY + 28 + (i / 3) * 24;
            boolean act = (i == selectedBone);
            drawBox(gg, bx, by, 94, 20, act ? 0xFF58111A : 0xFF1A1C24, act ? 0xFFD4AF37 : 0xFF4A4E5A, BONE_NAMES[i], 0xFFFFFFFF);
        }

        int py = startY + 84;
        for (int i = 0; i < 6; i++) {
            int y = py + i * 24;
            boolean isAngle = (i < 3);
            String l1 = isAngle ? "-15" : "-0.10";
            String l2 = isAngle ? "-5"  : "-0.02";
            String r1 = isAngle ? "+5"  : "+0.02";
            String r2 = isAngle ? "+15" : "+0.10";
            String valStr = isAngle ? String.format("%.0f", boneParams[i]) : String.format("%.3f", boneParams[i]);

            gg.drawString(font, POSE_PARAM_NAMES[i], cx, y + 6, 0xFFD0D0D0);
            drawBox(gg, cx + 138, y, 34, 20, 0xFF1A1C24, 0xFF5A5E6A, l1, 0xFFFFFFFF);
            drawBox(gg, cx + 174, y, 30, 20, 0xFF1A1C24, 0xFF5A5E6A, l2, 0xFFFFFFFF);
            gg.drawCenteredString(font, valStr, cx + 225, y + 6, 0xFFFFFFFF);
            drawBox(gg, cx + 246, y, 30, 20, 0xFF1A1C24, 0xFF5A5E6A, r1, 0xFFFFFFFF);
            drawBox(gg, cx + 278, y, 34, 20, 0xFF1A1C24, 0xFF5A5E6A, r2, 0xFFFFFFFF);
        }

        float sy = Math.max(0.55f, boneParams[5]);
        float sxz = 1.0f / (float) Math.sqrt(sy);
        gg.drawString(font, String.format("V=1: sx=sz=%.3f | Лимит: +/-38.2%% | Стамина: %.1f/40", sxz, VoxelFlowNative.getAnimStamina()), cx, py + 6 * 24 + 6, 0xFF7CE8A6);

        int px = cx + 324;
        drawBox(gg, px, startY, 185, 220, 0xFF101218, 0xFFD4AF37, null, 0);
        gg.drawString(font, "C11 Кукла + 8 лучей", px + 8, startY + 8, 0xFFD4AF37);
        renderPosePuppet3D(gg, px + 92, startY + 116, 72.0f);
    }

    @Override
    public boolean mouseClicked(double mx, double my, int button) {
        if (button != 0) return super.mouseClicked(mx, my, button);
        int startX = 16, startY = 34, leftW = 135, cx = startX + leftW + 14;

        if (hit(mx, my, startX, startY, leftW, 20))      { activeTab = 0; return true; }
        if (hit(mx, my, startX, startY + 72, leftW, 20)) { activeTab = 3; syncPoseFromC11(); return true; }
        if (hit(mx, my, startX, startY + 104, leftW, 20)) {
            Minecraft mc = Minecraft.getInstance();
            if (mc.player != null) {
                float rad = (float) Math.toRadians(mc.player.getYRot());
                float sx = (float) mc.player.getX() - (float) Math.sin(rad) * 2.5f;
                float sy = (float) mc.player.getY();
                float sz = (float) mc.player.getZ() + (float) Math.cos(rad) * 2.5f;
                VoxelFlowNative.duelistSpawn(sx, sy, sz, mc.player.getYRot() + 180.0f);
                mc.player.displayClientMessage(Component.literal("§a[VoxelFlow] Боец (Меч 2x7) заспавнен!"), true);
            }
            onClose();
            return true;
        }
        if (hit(mx, my, startX, startY + 156, leftW, 20)) {
            Minecraft mc = Minecraft.getInstance();
            float px = mc.player != null ? (float) mc.player.getX() : 0.0f;
            float py = mc.player != null ? (float) mc.player.getY() : 64.0f;
            float pz = mc.player != null ? (float) mc.player.getZ() : 0.0f;
            VoxelFlowNative.renderBenchToggle(px, py, pz);
            onClose();
            return true;
        }
        if (hit(mx, my, startX, startY + 128, leftW, 20)) {
            VoxelFlowNative.duelistClear();
            return true;
        }

        if (activeTab == 3) {
            if (hit(mx, my, cx,       startY, 96, 20)) { VoxelFlowNative.setAnimMode(VoxelFlowNative.getAnimMode() == 0 ? 1 : 0); syncPoseFromC11(); return true; }
            if (hit(mx, my, cx + 102, startY, 84, 20)) { VoxelFlowNative.setAnimMode(1); VoxelFlowNative.applyPosePreset(0); syncPoseFromC11(); return true; }
            if (hit(mx, my, cx + 192, startY, 84, 20)) { VoxelFlowNative.setAnimMode(1); VoxelFlowNative.applyPosePreset(1); syncPoseFromC11(); return true; }
            for (int i = 0; i < 6; i++) {
                int bx = cx + (i % 3) * 98;
                int by = startY + 28 + (i / 3) * 24;
                if (hit(mx, my, bx, by, 94, 20)) {
                    selectedBone = i;
                    syncPoseFromC11();
                    return true;
                }
            }
            int py = startY + 84;
            for (int i = 0; i < 6; i++) {
                int y = py + i * 24;
                float d1 = (i < 3) ? -15.0f : -0.10f;
                float d2 = (i < 3) ?  -5.0f : -0.02f;
                float d3 = (i < 3) ?   5.0f :  0.02f;
                float d4 = (i < 3) ?  15.0f :  0.10f;
                if (hit(mx, my, cx + 138, y, 34, 20)) { VoxelFlowNative.setAnimMode(1); adjustBoneParam(i, d1); return true; }
                if (hit(mx, my, cx + 174, y, 30, 20)) { VoxelFlowNative.setAnimMode(1); adjustBoneParam(i, d2); return true; }
                if (hit(mx, my, cx + 246, y, 30, 20)) { VoxelFlowNative.setAnimMode(1); adjustBoneParam(i, d3); return true; }
                if (hit(mx, my, cx + 278, y, 34, 20)) { VoxelFlowNative.setAnimMode(1); adjustBoneParam(i, d4); return true; }
            }
            return true;
        }

        for (int i = 0; i < CLASSES.length; i++) {
            int bx = cx + (i % 3) * 78;
            int by = startY + (i / 3) * 24;
            if (hit(mx, my, bx, by, 74, 20)) {
                selectedClass = i;
                editingName = false;
                syncLocalPreview();
                return true;
            }
        }

        int oy = startY + 68;
        for (int i = 0; i < 7; i++) {
            int y = oy + i * 24;
            if (hit(mx, my, cx + 152, y, 28, 20)) { addOre(i, -10); return true; }
            if (hit(mx, my, cx + 182, y, 24, 20)) { addOre(i, -1);  return true; }
            if (hit(mx, my, cx + 240, y, 24, 20)) { addOre(i, +1);  return true; }
            if (hit(mx, my, cx + 266, y, 28, 20)) { addOre(i, +10); return true; }
        }

        int ny = oy + 7 * 24 + 4;
        editingName = hit(mx, my, cx, ny, 294, 20);
        if (editingName) return true;

        int pyPal = ny + 23;
        for (int i = 0; i < COLOR_CODES.length; i++) {
            if (hit(mx, my, cx + i * 14, pyPal, 12, 12)) {
                customName += "\u00A7" + COLOR_CODES[i];
                editingName = true;
                return true;
            }
        }
        for (int i = 0; i < STYLE_CODES.length; i++) {
            if (hit(mx, my, cx + 174 + i * 20, pyPal, 18, 12)) {
                customName += "\u00A7" + STYLE_CODES[i];
                editingName = true;
                return true;
            }
        }

        if (hit(mx, my, cx, pyPal + 16, 294, 22)) {
            Minecraft mc = Minecraft.getInstance();
            float px = mc.player != null ? (float) mc.player.getX() : 0.0f;
            float py = mc.player != null ? (float) mc.player.getY() : 64.0f;
            float pz = mc.player != null ? (float) mc.player.getZ() : 0.0f;
            float yaw = mc.player != null ? mc.player.getYRot() : 0.0f;
            int slot = VoxelFlowNative.invSpawnFromForge(selectedClass, ores, customName, px, py, pz, yaw);
            if (mc.player != null) {
                mc.player.displayClientMessage(Component.literal("§6[VoxelFlow] Создано в C11-слот " + (slot + 1)), true);
            }
            onClose();
            return true;
        }
        return super.mouseClicked(mx, my, button);
    }

    @Override
    public boolean charTyped(char codePoint, int modifiers) {
        if (editingName && codePoint >= 32) {
            customName += codePoint;
            return true;
        }
        return super.charTyped(codePoint, modifiers);
    }

    @Override
    public boolean keyPressed(int keyCode, int scanCode, int modifiers) {
        if (editingName) {
            if (keyCode == GLFW.GLFW_KEY_BACKSPACE && !customName.isEmpty()) {
                customName = customName.substring(0, customName.length() - 1);
                return true;
            }
            if (keyCode == GLFW.GLFW_KEY_ENTER) {
                editingName = false;
                return true;
            }
        }
        return super.keyPressed(keyCode, scanCode, modifiers);
    }

    @Override
    public void removed() {
        if (iconTex != null) iconTex.close();
        super.removed();
    }

    @Override
    public boolean isPauseScreen() {
        return false;
    }
}
