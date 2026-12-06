package com.voxelflow.neoforge.client;

import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.network.chat.Component;
import org.lwjgl.glfw.GLFW;

import java.nio.ByteBuffer;

public final class VoxelFlowCombatInventoryScreen extends Screen {
    private static final String[] SLOT_TITLES = {
            "[1] БЛИЖНЕЕ",
            "[2] ДАЛЬНЕЕ",
            "[3] УНИВЕРСАЛ"
    };
    private static final String[] CLASS_NAMES = {
            "Меч", "Щит", "Копьё", "Топор", "Катана", "Молот"
    };

    private static final String[] ORE_SHORT = {
            "Железо", "Алмаз", "Незерит", "Камень", "Серебро", "Золото", "Лазурит"
    };

    private final long openedAtNs = System.nanoTime();
    private final ByteBuffer specBuf = VoxelFlowNative.allocStateBuffer();
    private final int[] hovOres = new int[7];

    /* Cached rubber layout computed once per screen init/resize */
    private int cachedW = -1, cachedH = -1;
    private int slotLeft, slotInnerW;
    private final int[] slotTop = new int[3];
    private final int[] slotBot = new int[3];
    private int reserveX, reserveY, reserveInnerW;

    public VoxelFlowCombatInventoryScreen() {
        super(Component.literal("VoxelFlow Combat Inventory"));
    }

    private void ensureLayout() {
        if (cachedW == width && cachedH == height) return;
        cachedW = width;
        cachedH = height;

        int slotRight = (int) ((-0.54f * 0.5f + 0.5f) * width);
        slotLeft = (int) ((-0.96f * 0.5f + 0.5f) * width) + 8;
        slotInnerW = Math.max(40, slotRight - slotLeft - 6);

        for (int s = 0; s < 3; s++) {
            float y1Ndc = 0.86f - s * 0.60f;
            float y0Ndc = y1Ndc - 0.54f;
            slotTop[s] = (int) ((1.0f - (y1Ndc * 0.5f + 0.5f)) * height);
            slotBot[s] = (int) ((1.0f - (y0Ndc * 0.5f + 0.5f)) * height);
        }

        int resRight = (int) ((0.24f * 0.5f + 0.5f) * width);
        reserveX = (int) ((-0.50f * 0.5f + 0.5f) * width) + 10;
        reserveY = (int) ((1.0f - (0.86f * 0.5f + 0.5f)) * height) + 8;
        reserveInnerW = Math.max(40, resRight - reserveX - 10);
    }

    @Override
    protected void init() {
        super.init();
        cachedW = -1;
        ensureLayout();
    }

    private int hitSlot(double mx, double my) {
        float nx = (float) (mx / Math.max(1, width)) * 2.0f - 1.0f;
        float ny = 1.0f - (float) (my / Math.max(1, height)) * 2.0f;
        if (nx < -0.96f || nx > -0.54f) return -1;
        for (int s = 0; s < 3; s++) {
            float y1 = 0.86f - s * 0.60f;
            float y0 = y1 - 0.54f;
            if (ny >= y0 && ny <= y1) return s;
        }
        return -1;
    }

    @Override
    public void renderBackground(GuiGraphics gg, int mouseX, int mouseY, float partialTick) {}

    @Override
    public void render(GuiGraphics gg, int mouseX, int mouseY, float partialTick) {
        ensureLayout();
        Minecraft mc = Minecraft.getInstance();
        int fbW = mc.getWindow().getWidth();
        int fbH = mc.getWindow().getHeight();
        int hov = hitSlot(mouseX, mouseY);

        float normMx = (float) (mouseX / Math.max(1.0, width)) * 2.0f - 1.0f;
        float normMy = 1.0f - (float) (mouseY / Math.max(1.0, height)) * 2.0f;
        float timeSec = (System.nanoTime() - openedAtNs) * 1e-9f;

        VoxelFlowNative.gl46RenderCombatInventory(fbW, fbH, normMx, normMy, timeSec, hov);

        int active = VoxelFlowNative.invGetActiveSlot();
        for (int s = 0; s < 3; s++) {
            int titleCol = (s == active || s == hov) ? 0xFFD4AF37 : 0xFFB0B4C0;
            String title = font.plainSubstrByWidth(SLOT_TITLES[s], slotInnerW);
            gg.drawString(font, title, slotLeft, slotTop[s] + 6, titleCol);

            boolean occ = VoxelFlowNative.invIsSlotOccupied(s);
            if (!occ) {
                gg.drawString(font, font.plainSubstrByWidth("— Пусто —", slotInnerW), slotLeft, slotBot[s] - 14, 0xFF5A5E6A);
                continue;
            }

            int cls = VoxelFlowNative.invGetSlotClass(s);
            String name = VoxelFlowNative.invGetSlotName(s);
            String clsLabel = (cls >= 0 && cls < CLASS_NAMES.length) ? CLASS_NAMES[cls] : "";
            String shown = name.isEmpty() ? clsLabel : name;

            if (s == hov && cls >= 0 && VoxelFlowNative.invGetSlotOres(s, hovOres) == 0) {
                /* Render inline stats & ore composition directly inside the hovered cell! */
                VoxelFlowNative.forgeWeapon(cls, hovOres, 15);
                VoxelFlowNative.readWeaponSpec(15, specBuf);

                float dmg   = Math.abs(specBuf.getFloat(0));
                float range = specBuf.getFloat(4);
                float cost  = Math.abs(specBuf.getFloat(8));
                float silv  = specBuf.getFloat(12);
                float artP  = specBuf.getFloat(16);
                float manaE = specBuf.getFloat(20);
                int wndDur  = specBuf.getInt(24);
                int windup  = wndDur & 0xFFFF;
                int dur     = (wndDur >>> 16) & 0xFFFF;
                int slots   = (specBuf.getInt(28) >>> 8) & 0xFF;

                int y = slotTop[s] + 19;
                int lineH = Math.max(9, Math.min(11, (slotBot[s] - slotTop[s] - 24) / 7));
                gg.drawString(font, font.plainSubstrByWidth(shown + " (" + clsLabel + ")", slotInnerW), slotLeft, y, 0xFFFFFFFF); y += lineH;
                gg.drawString(font, font.plainSubstrByWidth(String.format("Урон: %.1f | Замах: %d", dmg, windup), slotInnerW), slotLeft, y, 0xFFD0D0D0); y += lineH;
                gg.drawString(font, font.plainSubstrByWidth(String.format("Прочн: %d | Блок: +%.1f", dur, cost), slotInnerW), slotLeft, y, 0xFFD0D0D0); y += lineH;
                gg.drawString(font, font.plainSubstrByWidth(String.format("Дем: x%.2f | Дал: %.1fм", silv, range), slotInnerW), slotLeft, y, 0xFFA0C8FF); y += lineH;
                gg.drawString(font, font.plainSubstrByWidth(String.format("Арт: x%.2f | Ман: x%.2f (%d)", artP, manaE, slots), slotInnerW), slotLeft, y, 0xFF7CE8A6); y += lineH;

                StringBuilder oreSb = new StringBuilder();
                for (int i = 0; i < 7; i++) {
                    if (hovOres[i] > 0) {
                        if (oreSb.length() > 0) oreSb.append(" ");
                        oreSb.append(ORE_SHORT[i], 0, Math.min(3, ORE_SHORT[i].length())).append(":").append(hovOres[i]);
                    }
                }
                for (var ln : font.split(Component.literal(oreSb.toString()), slotInnerW)) {
                    if (y + 9 > slotBot[s] - 2) break;
                    gg.drawString(font, ln, slotLeft, y, 0xFFB0B4C0);
                    y += 10;
                }
            } else {
                gg.drawString(font, font.plainSubstrByWidth(shown, slotInnerW), slotLeft, slotBot[s] - 14, 0xFFFFFFFF);
            }
        }

        gg.drawString(font, font.plainSubstrByWidth("АРТЕФАКТЫ И БРОНЯ", reserveInnerW), reserveX, reserveY, 0xFFD4AF37);
    }

    @Override
    public boolean mouseClicked(double mx, double my, int button) {
        int s = hitSlot(mx, my);
        if (s >= 0) {
            if (button == 0) {
                VoxelFlowNative.invSelectSlot(s);
                return true;
            } else if (button == 1 && (s == 0 || s == 2)) {
                VoxelFlowNative.invSwapSlots(0, 2);
                return true;
            }
        }
        return super.mouseClicked(mx, my, button);
    }

    @Override
    public boolean keyPressed(int keyCode, int scanCode, int modifiers) {
        if (keyCode == GLFW.GLFW_KEY_TAB || keyCode == GLFW.GLFW_KEY_ESCAPE) {
            onClose();
            return true;
        }
        if (keyCode == GLFW.GLFW_KEY_G) {
            Minecraft mc = Minecraft.getInstance();
            if (mc.player != null) {
                VoxelFlowNative.invDropActive(
                        (float) mc.player.getX(), (float) mc.player.getY(),
                        (float) mc.player.getZ(), mc.player.getYRot());
            }
            return true;
        }
        return super.keyPressed(keyCode, scanCode, modifiers);
    }

    @Override
    public boolean isPauseScreen() {
        return false;
    }
}
