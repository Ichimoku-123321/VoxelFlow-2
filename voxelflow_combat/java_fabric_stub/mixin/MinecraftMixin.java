package com.voxelflow.fabric.mixin;

import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.platform.Window;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.server.packs.resources.Resource;
import com.voxelflow.fabric.client.VoxelFlowAtlasCache;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.Overlay;
import net.minecraft.client.gui.screens.Screen;
import org.jetbrains.annotations.Nullable;
import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL11;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

import java.io.File;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.Optional;

@Mixin(Minecraft.class)
public abstract class MinecraftMixin {
    @Shadow @Final private Window window;
    @Shadow @Final public File gameDirectory;
    @Shadow @Nullable private Overlay overlay;
    @Shadow @Nullable public Screen screen;
    @Shadow public abstract void setScreen(@Nullable Screen screen);
    @Shadow public abstract void stop();

    @Unique private boolean voxelflow$vsyncSet = false;
    @Unique private boolean voxelflow$inWorld = false;
    @Unique private boolean voxelflow$firstMouse = true;
    @Unique private boolean voxelflow$prevLmb = false;
    @Unique private boolean voxelflow$prevRmb = false;
    @Unique private boolean voxelflow$prevV = false;
    @Unique private boolean voxelflow$prevQ = false;
    @Unique private boolean voxelflow$prevTilde = false;
    @Unique private boolean voxelflow$prevEsc = false;
    @Unique private boolean voxelflow$cursorGrabbed = false;
    @Unique private boolean voxelflow$menuWaitRelease = false;
    @Unique private boolean voxelflow$devOpen = false;
    @Unique private boolean voxelflow$invOpen = false;
    @Unique private boolean voxelflow$prevE = false;
    @Unique private boolean voxelflow$prevInvQ = false;
    @Unique private int     voxelflow$prevInvNum = -1;
    @Unique private final float[] voxelflow$skyRgb = new float[3];
    @Unique private double  voxelflow$prevMx = 0.0, voxelflow$prevMy = 0.0;
    @Unique private float   voxelflow$yaw = 0.0f, voxelflow$pitch = 15.0f;
    @Unique private long    voxelflow$lastNs = 0L;
    @Unique private long    voxelflow$fpsNs = 0L;
    @Unique private int     voxelflow$fpsFrames = 0;
    @Unique private int     voxelflow$curFps = 60;
    @Unique private final double[] voxelflow$mx = new double[1];
    @Unique private final double[] voxelflow$my = new double[1];
    @Unique private final int[] voxelflow$ww = new int[1];
    @Unique private final int[] voxelflow$wh = new int[1];

    
    
    
    @Unique
    private void voxelflow$setGrabbed(long win, boolean grab) {
        if (this.voxelflow$cursorGrabbed != grab) {
            this.voxelflow$cursorGrabbed = grab;
            GLFW.glfwSetInputMode(win, GLFW.GLFW_CURSOR, grab ? GLFW.GLFW_CURSOR_DISABLED : GLFW.GLFW_CURSOR_NORMAL);
            this.voxelflow$firstMouse = true;
        }
    }

    @Inject(method = "pauseGame", at = @At("HEAD"), cancellable = true)
    private void voxelflow$cancelPauseGame(boolean pauseOnly, CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "runTick", at = @At("HEAD"), cancellable = true)
    private void voxelflow$overrideAllMinecraft(boolean renderLevel, CallbackInfo ci) {
        if (this.overlay != null) {
            return; /* Let vanilla finish loading resource packs / TextureAtlas BC1 upload first */
        }
        long win = this.window.getWindow();
        if (!this.voxelflow$vsyncSet) {
            GLFW.glfwSwapInterval(1); /* VSync ON */
            GLFW.glfwSetMouseButtonCallback(win, null); /* Detach vanilla MouseHandler (prevents grabMouse/recenter on click) */
            GLFW.glfwSetKeyCallback(win, null);         /* Detach vanilla KeyboardHandler (prevents PauseScreen on Esc) */
            GLFW.glfwSetScrollCallback(win, (w, dx, dy) -> {
                if (!this.voxelflow$inWorld || this.voxelflow$devOpen) {
                    VoxelFlowNative.gl46AddScroll((float) dy);
                } else if (!this.voxelflow$invOpen) {
                    if (dy > 0.0) VoxelFlowNative.stoneScrollSlot(-1);
                    else if (dy < 0.0) VoxelFlowNative.stoneScrollSlot(1);
                }
            });
            GLFW.glfwSetInputMode(win, GLFW.GLFW_STICKY_MOUSE_BUTTONS, GLFW.GLFW_TRUE);
            GLFW.glfwSetInputMode(win, GLFW.GLFW_CURSOR, GLFW.GLFW_CURSOR_NORMAL);
            this.voxelflow$cursorGrabbed = false;
            VoxelFlowNative.gl46SetUiCfgPath(this.gameDirectory.toPath().resolve("voxelflow_ui.cfg").toAbsolutePath().toString());
            this.voxelflow$uploadMcDirtBg();
            this.voxelflow$vsyncSet = true;
            this.voxelflow$lastNs = System.nanoTime();
        }

        if (this.window.shouldClose()) {
            System.out.println("[VoxelFlow][Mixin] stop(): window.shouldClose() == true");
            VoxelFlowNative.stoneSave();
            this.stop();
            ci.cancel();
            return;
        }

        if (this.screen != null) {
            this.screen = null;
        }
        GLFW.glfwPollEvents();
        GLFW.glfwGetCursorPos(win, this.voxelflow$mx, this.voxelflow$my);
        GLFW.glfwGetWindowSize(win, this.voxelflow$ww, this.voxelflow$wh);

        int fbW = this.window.getWidth();
        int fbH = this.window.getHeight();

        if (!this.voxelflow$inWorld) {
            float scaleX = (this.voxelflow$ww[0] > 0) ? ((float) fbW / (float) this.voxelflow$ww[0]) : 1.0f;
            float scaleY = (this.voxelflow$wh[0] > 0) ? ((float) fbH / (float) this.voxelflow$wh[0]) : 1.0f;
            float mx = (float) this.voxelflow$mx[0] * scaleX;
            float my = (float) this.voxelflow$my[0] * scaleY;
            this.voxelflow$setGrabbed(win, false);
            int rawDown = (GLFW.glfwGetMouseButton(win, GLFW.GLFW_MOUSE_BUTTON_LEFT) == GLFW.GLFW_PRESS) ? 1 : 0;
            if (this.voxelflow$menuWaitRelease) {
                if (rawDown == 0) this.voxelflow$menuWaitRelease = false;
                rawDown = 0;
            }
            int down = rawDown;

            int action = VoxelFlowNative.gl46RenderMainMenu(fbW, fbH, mx, my, down);
            if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_ENTER) == GLFW.GLFW_PRESS) action = 2;
            if (action == 1) {
                System.out.println("[VoxelFlow][Mixin] stop(): menu action == 1");
                VoxelFlowNative.stoneSave();
                this.stop();
            } else if (action == 2) {
                int dirtL   = VoxelFlowAtlasCache.getLayerByName("block/dirt", -1);
                int cobbleL = VoxelFlowAtlasCache.getLayerByName("block/cobblestone", -1);
                int stoneL  = VoxelFlowAtlasCache.getLayerByName("block/stone", -1);
                boolean needDirectBlocks = (dirtL < 0 || cobbleL < 0 || stoneL < 0);
                if (needDirectBlocks) {
                    stoneL = 0; dirtL = 1; cobbleL = 2;
                }
                String savePath = this.gameDirectory.toPath().resolve("voxelflow_stone_world.bin").toAbsolutePath().toString();
                VoxelFlowNative.stoneInit(dirtL, cobbleL, stoneL, savePath);
                this.voxelflow$uploadMcBlockSprites();
                int[] stages = new int[10];
                for (int i = 0; i < 10; i++) {
                    stages[i] = needDirectBlocks ? (3 + i) : VoxelFlowAtlasCache.getLayerByName("block/destroy_stage_" + i, -1);
                }
                VoxelFlowNative.stoneSetDestroyStages(stages);
                this.voxelflow$uploadMcSkyTextures();
                this.voxelflow$inWorld = true;
                this.voxelflow$firstMouse = true;
                this.voxelflow$prevLmb = true;
                this.voxelflow$prevRmb = false;
                this.voxelflow$lastNs = System.nanoTime();
                this.voxelflow$setGrabbed(win, true);
            }
        } else {
            boolean focused = (GLFW.glfwGetWindowAttrib(win, GLFW.GLFW_FOCUSED) == GLFW.GLFW_TRUE);
            if (!focused) {
                this.voxelflow$setGrabbed(win, false);
                this.voxelflow$firstMouse = true;
            } else {
                boolean escDown = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_ESCAPE) == GLFW.GLFW_PRESS);
                boolean escEdge = escDown && !this.voxelflow$prevEsc;
                this.voxelflow$prevEsc = escDown;
                if (escEdge) {
                    if (this.voxelflow$invOpen) {
                        this.voxelflow$invOpen = false;
                    } else if (this.voxelflow$devOpen) {
                        this.voxelflow$devOpen = false;
                    } else {
                        VoxelFlowNative.stoneSave();
                        this.voxelflow$inWorld = false;
                        this.voxelflow$setGrabbed(win, false);
                        GLFW.glfwSwapBuffers(win);
                        ci.cancel();
                        return;
                    }
                }
                boolean eDown = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_E) == GLFW.GLFW_PRESS);
                if (eDown && !this.voxelflow$prevE && !this.voxelflow$devOpen) {
                    this.voxelflow$invOpen = !this.voxelflow$invOpen;
                    this.voxelflow$firstMouse = true;
                }
                this.voxelflow$prevE = eDown;

                boolean tildeDown = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_GRAVE_ACCENT) == GLFW.GLFW_PRESS);
                if (tildeDown && !this.voxelflow$prevTilde) {
                    this.voxelflow$devOpen = !this.voxelflow$devOpen;
                    this.voxelflow$firstMouse = true;
                }
                this.voxelflow$prevTilde = tildeDown;

                long now = System.nanoTime();
                float dt = Math.min(0.05f, Math.max(0.0005f, (now - this.voxelflow$lastNs) * 1e-9f));
                this.voxelflow$lastNs = now;

                int rDist = 16;
                if (this.voxelflow$devOpen || this.voxelflow$invOpen) {
                    if (GLFW.glfwGetInputMode(win, GLFW.GLFW_CURSOR) != GLFW.GLFW_CURSOR_NORMAL) {
                        this.voxelflow$setGrabbed(win, false);
                    }
                    VoxelFlowNative.stoneStep(dt, 0.0f, 0.0f, 0, 0, 0, 0, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                } else {
                    if (GLFW.glfwGetInputMode(win, GLFW.GLFW_CURSOR) != GLFW.GLFW_CURSOR_DISABLED) {
                        this.voxelflow$setGrabbed(win, true);
                        this.voxelflow$firstMouse = true;
                    }
                    if (this.voxelflow$firstMouse) {
                        this.voxelflow$prevMx = this.voxelflow$mx[0];
                        this.voxelflow$prevMy = this.voxelflow$my[0];
                        this.voxelflow$firstMouse = false;
                    } else {
                        double dx = this.voxelflow$mx[0] - this.voxelflow$prevMx;
                        double dy = this.voxelflow$my[0] - this.voxelflow$prevMy;
                        this.voxelflow$prevMx = this.voxelflow$mx[0];
                        this.voxelflow$prevMy = this.voxelflow$my[0];
                        this.voxelflow$yaw += (float) (dx * 0.14);
                        this.voxelflow$pitch += (float) (dy * 0.14);
                        if (this.voxelflow$pitch > 89.0f) this.voxelflow$pitch = 89.0f;
                        if (this.voxelflow$pitch < -89.0f) this.voxelflow$pitch = -89.0f;
                    }

                    for (int k = 0; k < 9; k++) {
                        if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_1 + k) == GLFW.GLFW_PRESS) VoxelFlowNative.stoneSelect(k + 1);
                    }

                    boolean lmb = (GLFW.glfwGetMouseButton(win, GLFW.GLFW_MOUSE_BUTTON_LEFT) == GLFW.GLFW_PRESS);
                    boolean rmb = (GLFW.glfwGetMouseButton(win, GLFW.GLFW_MOUSE_BUTTON_RIGHT) == GLFW.GLFW_PRESS);
                    if (lmb && !this.voxelflow$prevLmb) VoxelFlowNative.stoneBreak();
                    if (rmb && !this.voxelflow$prevRmb) VoxelFlowNative.stonePlace();
                    this.voxelflow$prevLmb = lmb;
                    this.voxelflow$prevRmb = rmb;

                    float fwd = 0.0f, strafe = 0.0f;
                    if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_W) == GLFW.GLFW_PRESS) fwd += 1.0f;
                    if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_S) == GLFW.GLFW_PRESS) fwd -= 1.0f;
                    if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_D) == GLFW.GLFW_PRESS) strafe += 1.0f;
                    if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_A) == GLFW.GLFW_PRESS) strafe -= 1.0f;
                    int up   = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_SPACE) == GLFW.GLFW_PRESS) ? 1 : 0;
                    int down = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_LEFT_SHIFT) == GLFW.GLFW_PRESS) ? 1 : 0;
                    int fast = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_LEFT_CONTROL) == GLFW.GLFW_PRESS) ? 1 : 0;
                    boolean vDown = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_V) == GLFW.GLFW_PRESS);
                    boolean qDown = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_Q) == GLFW.GLFW_PRESS);
                    int toggleFly = (vDown && !this.voxelflow$prevV) ? 1 : 0;
                    if (qDown && !this.voxelflow$prevQ) VoxelFlowNative.stoneThrowItem(this.voxelflow$yaw, this.voxelflow$pitch);
                    this.voxelflow$prevV = vDown;
                    this.voxelflow$prevQ = qDown;

                    VoxelFlowNative.stoneStep(dt, fwd, strafe, up, down, fast, toggleFly, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                }

                GL11.glViewport(0, 0, fbW, fbH);
                this.voxelflow$fpsFrames++;
                if (this.voxelflow$fpsNs == 0L) this.voxelflow$fpsNs = now;
                if (now - this.voxelflow$fpsNs >= 1_000_000_000L) {
                    this.voxelflow$curFps = this.voxelflow$fpsFrames;
                    this.voxelflow$fpsFrames = 0;
                    this.voxelflow$fpsNs = now;
                }
                VoxelFlowNative.stoneGetSkyClear(this.voxelflow$skyRgb);
                GL11.glDisable(GL11.GL_SCISSOR_TEST);
                GL11.glDisable(GL11.GL_BLEND);
                GL11.glEnable(GL11.GL_DEPTH_TEST);
                GL11.glDepthFunc(GL11.GL_LEQUAL);
                GL11.glDepthMask(true);
                GL11.glEnable(GL11.GL_CULL_FACE);
                GL11.glCullFace(GL11.GL_BACK);
                GL11.glFrontFace(GL11.GL_CCW);
                GL11.glClearColor(this.voxelflow$skyRgb[0], this.voxelflow$skyRgb[1], this.voxelflow$skyRgb[2], 1.0f);
                GL11.glClear(GL11.GL_COLOR_BUFFER_BIT | GL11.GL_DEPTH_BUFFER_BIT);

                VoxelFlowNative.stoneSetBlur((this.voxelflow$devOpen || this.voxelflow$invOpen) ? 1.0f : 0.0f);
                VoxelFlowNative.stoneDraw(fbW, fbH, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                VoxelFlowNative.stoneDrawHud(fbW, fbH, this.voxelflow$curFps);
                if (this.voxelflow$devOpen || this.voxelflow$invOpen) {
                    float scaleX = (this.voxelflow$ww[0] > 0) ? ((float) fbW / (float) this.voxelflow$ww[0]) : 1.0f;
                    float scaleY = (this.voxelflow$wh[0] > 0) ? ((float) fbH / (float) this.voxelflow$wh[0]) : 1.0f;
                    float mx = (float) this.voxelflow$mx[0] * scaleX;
                    float my = (float) this.voxelflow$my[0] * scaleY;
                    int lmb = (GLFW.glfwGetMouseButton(win, GLFW.GLFW_MOUSE_BUTTON_LEFT) == GLFW.GLFW_PRESS) ? 1 : 0;
                    int rmb = (GLFW.glfwGetMouseButton(win, GLFW.GLFW_MOUSE_BUTTON_RIGHT) == GLFW.GLFW_PRESS) ? 1 : 0;
                    if (this.voxelflow$devOpen) VoxelFlowNative.gl46DrawDevTilde(fbW, fbH, mx, my, lmb);
                    else {
                        int shift = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_LEFT_SHIFT) == GLFW.GLFW_PRESS ||
                                     GLFW.glfwGetKey(win, GLFW.GLFW_KEY_RIGHT_SHIFT) == GLFW.GLFW_PRESS) ? 1 : 0;
                        int ctrl  = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_LEFT_CONTROL) == GLFW.GLFW_PRESS ||
                                     GLFW.glfwGetKey(win, GLFW.GLFW_KEY_RIGHT_CONTROL) == GLFW.GLFW_PRESS) ? 1 : 0;
                        boolean qNow = (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_Q) == GLFW.GLFW_PRESS);
                        int qEdge = (qNow && !this.voxelflow$prevInvQ) ? 1 : 0;
                        this.voxelflow$prevInvQ = qNow;
                        int numNow = -1;
                        for (int k = 0; k < 9; k++) {
                            if (GLFW.glfwGetKey(win, GLFW.GLFW_KEY_1 + k) == GLFW.GLFW_PRESS) { numNow = k; break; }
                        }
                        int key1to9 = (numNow >= 0 && numNow != this.voxelflow$prevInvNum) ? numNow : -1;
                        this.voxelflow$prevInvNum = numNow;
                        VoxelFlowNative.gl46DrawInventory(fbW, fbH, mx, my, lmb, rmb, shift, ctrl, qEdge, key1to9);
                    }
                }
            }
        }

        GLFW.glfwSwapBuffers(win);
        ci.cancel();
    }



    @Unique
    private void voxelflow$uploadSingleBlock16(net.minecraft.server.packs.resources.ResourceManager rm, String path, int layer) {
        try {
            Optional<Resource> res = rm.getResource(ResourceLocation.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int abgr = img.getPixelRGBA((x * w) / 16, (y * h) / 16);
                            buf.put((byte) (abgr & 0xFF));
                            buf.put((byte) ((abgr >> 8) & 0xFF));
                            buf.put((byte) ((abgr >> 16) & 0xFF));
                            buf.put((byte) ((abgr >> 24) & 0xFF));
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.glUploadSpriteBC1(layer, buf, 16, 16);
                    if (layer >= 0 && layer <= 2) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                }
            }
        } catch (Throwable ignored) {
        }
    }

    @Unique
    private void voxelflow$uploadMcBlockSprites() {
        var rm = Minecraft.getInstance().getResourceManager();
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/stone.png", 0);
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/dirt.png", 1);
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/cobblestone.png", 2);
        for (int i = 0; i < 10; i++) {
            this.voxelflow$uploadSingleBlock16(rm, "textures/block/destroy_stage_" + i + ".png", 3 + i);
        }
    }

    @Unique
    private void voxelflow$uploadMcDirtBg() {
        try {
            var rm = Minecraft.getInstance().getResourceManager();
            Optional<Resource> res = rm.getResource(ResourceLocation.withDefaultNamespace("textures/block/dirt.png"));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    for (int y = 0; y < 16; y++) {
                        for (int x = 0; x < 16; x++) {
                            int abgr = img.getPixelRGBA((x * w) / 16, (y * h) / 16);
                            buf.put((byte) (abgr & 0xFF));
                            buf.put((byte) ((abgr >> 8) & 0xFF));
                            buf.put((byte) ((abgr >> 16) & 0xFF));
                            buf.put((byte) ((abgr >> 24) & 0xFF));
                        }
                    }
                    buf.flip();
                    VoxelFlowNative.uiUploadDirtTex(buf);
                }
            }
        } catch (Throwable ignored) {
        }
    }

    @Unique
    private void voxelflow$uploadMcSkyTextures() {
        try {
            var rm = Minecraft.getInstance().getResourceManager();
            ByteBuffer sunBuf = null;
            ByteBuffer moonBuf = null;

            Optional<Resource> sunRes = rm.getResource(ResourceLocation.withDefaultNamespace("textures/environment/sun.png"));
            if (sunRes.isPresent()) {
                try (InputStream is = sunRes.get().open(); NativeImage img = NativeImage.read(is)) {
                    sunBuf = ByteBuffer.allocateDirect(32 * 32 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    for (int y = 0; y < 32; y++) {
                        for (int x = 0; x < 32; x++) {
                            int abgr = img.getPixelRGBA((x * w) / 32, (y * h) / 32);
                            sunBuf.put((byte) (abgr & 0xFF));
                            sunBuf.put((byte) ((abgr >> 8) & 0xFF));
                            sunBuf.put((byte) ((abgr >> 16) & 0xFF));
                            sunBuf.put((byte) ((abgr >> 24) & 0xFF));
                        }
                    }
                    sunBuf.flip();
                }
            }

            Optional<Resource> moonRes = rm.getResource(ResourceLocation.withDefaultNamespace("textures/environment/moon_phases.png"));
            if (moonRes.isPresent()) {
                try (InputStream is = moonRes.get().open(); NativeImage img = NativeImage.read(is)) {
                    moonBuf = ByteBuffer.allocateDirect(32 * 32 * 4);
                    int cellW = Math.max(1, img.getWidth() / 4);
                    int cellH = Math.max(1, img.getHeight() / 2);
                    for (int y = 0; y < 32; y++) {
                        for (int x = 0; x < 32; x++) {
                            int abgr = img.getPixelRGBA((x * cellW) / 32, (y * cellH) / 32);
                            moonBuf.put((byte) (abgr & 0xFF));
                            moonBuf.put((byte) ((abgr >> 8) & 0xFF));
                            moonBuf.put((byte) ((abgr >> 16) & 0xFF));
                            moonBuf.put((byte) ((abgr >> 24) & 0xFF));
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
