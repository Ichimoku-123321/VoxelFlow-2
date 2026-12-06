package com.voxelflow.fabric.client;

import com.mojang.blaze3d.systems.RenderSystem;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.network.chat.Component;
import org.joml.Matrix4f;
import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL11;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public final class VoxelFlowEngineScreen extends Screen {
    private static final String[] BLK_NAMES = {
            "Воздух", "Трава", "Земля", "Камень", "Песок", "Кристалл (свет)", "Доски"
    };

    private final Screen parent;
    private final ByteBuffer vpBuf = ByteBuffer.allocateDirect(64).order(ByteOrder.LITTLE_ENDIAN);
    private final ByteBuffer stBuf = ByteBuffer.allocateDirect(68).order(ByteOrder.LITTLE_ENDIAN);
    private final Matrix4f projMat = new Matrix4f();
    private final Matrix4f viewMat = new Matrix4f();
    private final Matrix4f vpMat   = new Matrix4f();

    private float yawDeg = 0.0f;
    private float pitchDeg = 12.0f;
    private float timeOfDay = 0.10f; /* 0.0 = noon, 0.25 = sunset, 0.5 = midnight */
    private long  lastNs = 0L;
    private double prevMouseX = 0.0, prevMouseY = 0.0;
    private boolean firstMouse = true;
    private int renderDistChunks = 7;

    public VoxelFlowEngineScreen(Screen parent) {
        super(Component.literal("VoxelFlow C11 Native Engine"));
        this.parent = parent;
    }

    @Override
    protected void init() {
        VoxelFlowNative.vxInit();
        int g = VoxelFlowAtlasCache.getLayerByName("block/moss_block",
                VoxelFlowAtlasCache.getLayerByName("block/grass_block_top", 1));
        int d = VoxelFlowAtlasCache.getLayerByName("block/dirt", 2);
        int s = VoxelFlowAtlasCache.getLayerByName("block/stone", 3);
        int a = VoxelFlowAtlasCache.getLayerByName("block/sand", 4);
        int l = VoxelFlowAtlasCache.getLayerByName("block/glowstone", 5);
        int w = VoxelFlowAtlasCache.getLayerByName("block/oak_planks", 6);
        VoxelFlowNative.vxSetBlockTextures(g, d, s, a, l, w);

        long win = Minecraft.getInstance().getWindow().getWindow();
        GLFW.glfwSetInputMode(win, GLFW.GLFW_CURSOR, GLFW.GLFW_CURSOR_DISABLED);
        firstMouse = true;
        lastNs = System.nanoTime();
    }

    @Override
    public void onClose() {
        long win = Minecraft.getInstance().getWindow().getWindow();
        GLFW.glfwSetInputMode(win, GLFW.GLFW_CURSOR, GLFW.GLFW_CURSOR_NORMAL);
        Minecraft.getInstance().setScreen(parent);
    }

    @Override
    public boolean isPauseScreen() {
        return false;
    }

    @Override
    public void mouseMoved(double mx, double my) {
        if (firstMouse) {
            prevMouseX = mx;
            prevMouseY = my;
            firstMouse = false;
            return;
        }
        double dx = mx - prevMouseX;
        double dy = my - prevMouseY;
        prevMouseX = mx;
        prevMouseY = my;

        yawDeg += (float) (dx * 0.14);
        pitchDeg += (float) (dy * 0.14);
        if (pitchDeg > 89.0f) pitchDeg = 89.0f;
        if (pitchDeg < -89.0f) pitchDeg = -89.0f;
    }

    @Override
    public boolean mouseClicked(double mx, double my, int button) {
        if (button == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            VoxelFlowNative.vxBreakBlock();
            return true;
        }
        if (button == GLFW.GLFW_MOUSE_BUTTON_RIGHT) {
            VoxelFlowNative.vxPlaceBlock();
            return true;
        }
        return super.mouseClicked(mx, my, button);
    }

    @Override
    public boolean keyPressed(int keyCode, int scanCode, int modifiers) {
        if (keyCode == GLFW.GLFW_KEY_ESCAPE) {
            onClose();
            return true;
        }
        if (keyCode == GLFW.GLFW_KEY_V) {
            VoxelFlowNative.vxStep(0.0f, 0, 0, 0, 0, 1, yawDeg, pitchDeg, renderDistChunks);
            return true;
        }
        if (keyCode == GLFW.GLFW_KEY_N) {
            timeOfDay = (timeOfDay + 0.125f) % 1.0f;
            return true;
        }
        if (keyCode >= GLFW.GLFW_KEY_1 && keyCode <= GLFW.GLFW_KEY_6) {
            VoxelFlowNative.vxSelectBlock((keyCode - GLFW.GLFW_KEY_1) + 1);
            return true;
        }
        return super.keyPressed(keyCode, scanCode, modifiers);
    }

    @Override
    public void render(GuiGraphics gg, int mouseX, int mouseY, float partialTick) {
        Minecraft mc = Minecraft.getInstance();
        long win = mc.getWindow().getWindow();
        long now = System.nanoTime();
        float dt = (lastNs == 0L) ? 0.016f : Math.min(0.05f, Math.max(0.0005f, (now - lastNs) * 1e-9f));
        lastNs = now;

        float fwd = 0.0f, strafe = 0.0f;
        if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_W) == GLFW.GLFW_PRESS) fwd += 1.0f;
        if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_S) == GLFW.GLFW_PRESS) fwd -= 1.0f;
        if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_D) == GLFW.GLFW_PRESS) strafe += 1.0f;
        if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_A) == GLFW.GLFW_PRESS) strafe -= 1.0f;
        int jump = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_SPACE) == GLFW.GLFW_PRESS) ? 1 : 0;
        int crouch = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_LEFT_SHIFT) == GLFW.GLFW_PRESS) ? 1 : 0;

        VoxelFlowNative.vxStep(dt, fwd, strafe, jump, crouch, 0, yawDeg, pitchDeg, renderDistChunks);
        VoxelFlowNative.vxGetStats(stBuf);

        int activeSec  = stBuf.getInt(0);
        int meshedSec  = stBuf.getInt(4);
        int totalFaces = stBuf.getInt(8);
        int pendingGen = stBuf.getInt(12);
        float px = stBuf.getFloat(16);
        float py = stBuf.getFloat(20);
        float pz = stBuf.getFloat(24);
        int hitValid = stBuf.getInt(40);
        int hitX = stBuf.getInt(44), hitY = stBuf.getInt(48), hitZ = stBuf.getInt(52);
        int flyMode = stBuf.get(64) & 0xFF;
        int selBlk  = stBuf.get(66) & 0xFF;

        /* Sky background from timeOfDay */
        float sunY = (float) Math.cos(timeOfDay * Math.PI * 2.0);
        float day = Math.max(0.0f, Math.min(1.0f, sunY * 1.8f + 0.25f));
        float skyR = 0.03f + 0.44f * day;
        float skyG = 0.04f + 0.56f * day;
        float skyB = 0.09f + 0.78f * day;

        int fbW = mc.getWindow().getWidth();
        int fbH = mc.getWindow().getHeight();

        RenderSystem.viewport(0, 0, fbW, fbH);
        GL11.glClearColor(skyR, skyG, skyB, 1.0f);
        GL11.glClear(GL11.GL_COLOR_BUFFER_BIT | GL11.GL_DEPTH_BUFFER_BIT);

        float yr = (float) Math.toRadians(yawDeg);
        float pr = (float) Math.toRadians(pitchDeg);
        float cp = (float) Math.cos(pr);
        float dx = (float) (-Math.sin(yr) * cp);
        float dy = (float) (-Math.sin(pr));
        float dz = (float) (Math.cos(yr) * cp);

        projMat.setPerspective((float) Math.toRadians(75.0), (float) fbW / Math.max(1, fbH), 0.1f, 512.0f);
        viewMat.setLookAt(px, py + 1.62f, pz, px + dx, py + 1.62f + dy, pz + dz, 0.0f, 1.0f, 0.0f);
        vpMat.set(projMat).mul(viewMat);
        vpBuf.clear();
        vpMat.get(0, vpBuf);

        RenderSystem.enableDepthTest();
        RenderSystem.depthMask(true);
        RenderSystem.disableBlend();
        RenderSystem.enableCull();

        VoxelFlowNative.vxDraw(vpBuf, dx, dy, dz, timeOfDay, renderDistChunks * 16.0f);

        /* Crosshair + DOD Telemetry HUD */
        int sw = this.width, sh = this.height;
        int cx = sw / 2, cy = sh / 2;
        gg.fill(cx - 5, cy, cx + 6, cy + 1, 0xE0FFFFFF);
        gg.fill(cx, cy - 5, cx + 1, cy + 6, 0xE0FFFFFF);

        long usedMb = (Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory()) >> 20;
        gg.fill(8, 8, 320, 92, 0xCC0D0E13);
        gg.fill(8, 8, 320, 9, 0xFFD4AF37);
        gg.drawString(mc.font, "VOXELFLOW 100% C11 DOD ENGINE (0 Java Chunks)", 14, 14, 0xFFD4AF37);
        gg.drawString(mc.font, String.format("FPS: %d | JVM Heap: %d MB (Zero GC)", mc.getFps(), usedMb), 14, 26, 0xFFFFFFFF);
        gg.drawString(mc.font, String.format("Секций: %d (меш: %d, очередь: %d) | Граней: %,d",
                activeSec, meshedSec, pendingGen, totalFaces), 14, 38, 0xFF7CE8A6);
        gg.drawString(mc.font, String.format("Pos: %.1f %.1f %.1f | %s | Время: %.2f (N)",
                px, py, pz, flyMode != 0 ? "ПОЛЁТ (V)" : "ХОДЬБА (V)", timeOfDay), 14, 50, 0xFFA0C8FF);
        String blkName = (selBlk < BLK_NAMES.length) ? BLK_NAMES[selBlk] : "?";
        gg.drawString(mc.font, String.format("Блок [1-6]: %s | Прицел: %s",
                blkName, hitValid != 0 ? (hitX + "," + hitY + "," + hitZ) : "—"), 14, 62, 0xFFFFD080);
        gg.drawString(mc.font, "ЛКМ: сломать | ПКМ: поставить | Esc: выход", 14, 74, 0xFFB0B0B8);
    }
}
