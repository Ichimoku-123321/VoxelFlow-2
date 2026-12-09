package com.voxelflow.fabric.mixin;

import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.platform.Window;
import com.voxelflow.fabric.client.VoxelFlowAtlasCache;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.resources.Identifier;
import net.minecraft.server.packs.resources.Resource;
import org.jetbrains.annotations.Nullable;
import org.lwjgl.opengl.GL11;
import org.lwjgl.sdl.SDLEvents;
import org.lwjgl.sdl.SDLKeyboard;
import org.lwjgl.sdl.SDLMouse;
import org.lwjgl.sdl.SDLScancode;
import org.lwjgl.sdl.SDLVideo;
import org.lwjgl.sdl.SDL_Event;
import org.lwjgl.system.MemoryStack;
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
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.util.Optional;

@Mixin(Minecraft.class)
public abstract class MinecraftMixin {
    @Shadow @Final private Window window;
    @Shadow @Final public File gameDirectory;
    @Shadow public abstract void stop();

    @Unique private boolean voxelflow$vsyncSet = false;
    @Unique private long voxelflow$vkWin = 0L;
    @Unique private boolean voxelflow$inWorld = false;
    @Unique private boolean voxelflow$firstMouse = true;
    @Unique private boolean voxelflow$prevLmb = false;
    @Unique private boolean voxelflow$prevRmb = false;
    @Unique private boolean voxelflow$prevMmb = false;
    @Unique private boolean voxelflow$prevV = false;
    @Unique private boolean voxelflow$prevQ = false;
    @Unique private boolean voxelflow$prevLBrack = false;
    @Unique private boolean voxelflow$prevRBrack = false;
    @Unique private boolean voxelflow$prevTilde = false;
    @Unique private boolean voxelflow$prevEsc = false;
    @Unique private boolean voxelflow$cursorGrabbed = false;
    @Unique private boolean voxelflow$menuWaitRelease = false;
    @Unique private boolean voxelflow$devOpen = false;
    @Unique private boolean voxelflow$invOpen = false;
    @Unique private boolean voxelflow$openedFromWorld = false;
    @Unique private boolean voxelflow$spritesUploaded = false;
    @Unique private boolean voxelflow$prevE = false;
    @Unique private boolean voxelflow$prevInvQ = false;
    @Unique private int     voxelflow$prevInvNum = -1;
    @Unique private boolean voxelflow$quitRequested = false;
    @Unique private final float[] voxelflow$skyRgb = new float[3];
    @Unique private float   voxelflow$yaw = 0.0f, voxelflow$pitch = 15.0f;
    @Unique private long    voxelflow$lastNs = 0L;
    @Unique private long    voxelflow$fpsNs = 0L;
    @Unique private int     voxelflow$fpsFrames = 0;
    @Unique private int     voxelflow$curFps = 60;
    @Unique private long    voxelflow$frameStartNs = 0L;

    @Unique
    private static boolean voxelflow$key(ByteBuffer keys, int scancode) {
        return keys != null && scancode >= 0 && scancode < keys.limit() && keys.get(scancode) != 0;
    }

    @Unique
    private void voxelflow$setGrabbed(long win, boolean grab) {
        if (this.voxelflow$cursorGrabbed != grab) {
            this.voxelflow$cursorGrabbed = grab;
            SDLMouse.SDL_SetWindowRelativeMouseMode(win, grab);
            this.voxelflow$firstMouse = true;
        }
    }

    @Inject(method = "pauseGame", at = @At("HEAD"), cancellable = true)
    private void voxelflow$cancelPauseGame(boolean pauseOnly, CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "runTick", at = @At("HEAD"), cancellable = true)
    private void voxelflow$overrideAllMinecraft(boolean renderLevel, CallbackInfo ci) {
        if (!VoxelFlowAtlasCache.isAtlasReady()) {
            return; /* Let vanilla finish loading resource packs / TextureAtlas BC1 upload first */
        }
        long vanillaWin = this.window.handle();
        if (!this.voxelflow$vsyncSet) {
            SDLVideo.SDL_HideWindow(vanillaWin);
            long vkWin = SDLVideo.SDL_CreateWindow(
                    "VoxelFlow 26.3 (Vulkan 1.3)",
                    1280, 720,
                    SDLVideo.SDL_WINDOW_VULKAN | SDLVideo.SDL_WINDOW_RESIZABLE
            );
            this.voxelflow$vkWin = (vkWin != 0L) ? vkWin : vanillaWin;
            if (vkWin != 0L) {
                VoxelFlowNative.vkInit(vkWin, 1280, 720);
            }
            SDLMouse.SDL_SetWindowRelativeMouseMode(this.voxelflow$vkWin, false);
            this.voxelflow$cursorGrabbed = false;
            VoxelFlowNative.gl46SetUiCfgPath(this.gameDirectory.toPath().resolve("voxelflow_ui.cfg").toAbsolutePath().toString());
            this.voxelflow$uploadMcDirtBg();
            this.voxelflow$vsyncSet = true;
            this.voxelflow$lastNs = System.nanoTime();
        }
        long win = this.voxelflow$vkWin;

        float mxPos = 0.0f, myPos = 0.0f, relDx = 0.0f, relDy = 0.0f;
        int winW = 1, winH = 1, fbW = 1, fbH = 1, mouseMask = 0;

        try (MemoryStack stack = MemoryStack.stackPush()) {
            SDL_Event ev = SDL_Event.malloc(stack);
            while (SDLEvents.SDL_PollEvent(ev)) {
                int type = ev.type();
                if (type == SDLEvents.SDL_EVENT_QUIT || type == SDLEvents.SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    this.voxelflow$quitRequested = true;
                } else if (type == SDLEvents.SDL_EVENT_MOUSE_WHEEL) {
                    float dy = ev.wheel().y();
                    if (!this.voxelflow$inWorld || this.voxelflow$devOpen || this.voxelflow$invOpen) {
                        VoxelFlowNative.gl46AddScroll(dy);
                    } else {
                        if (dy > 0.0f) VoxelFlowNative.stoneScrollSlot(-1);
                        else if (dy < 0.0f) VoxelFlowNative.stoneScrollSlot(1);
                    }
                }
            }

            FloatBuffer mxBuf = stack.mallocFloat(1);
            FloatBuffer myBuf = stack.mallocFloat(1);
            FloatBuffer dxBuf = stack.mallocFloat(1);
            FloatBuffer dyBuf = stack.mallocFloat(1);
            IntBuffer wwBuf = stack.mallocInt(1);
            IntBuffer whBuf = stack.mallocInt(1);
            IntBuffer fwBuf = stack.mallocInt(1);
            IntBuffer fhBuf = stack.mallocInt(1);

            mouseMask = SDLMouse.SDL_GetMouseState(mxBuf, myBuf);
            SDLMouse.SDL_GetRelativeMouseState(dxBuf, dyBuf);
            SDLVideo.SDL_GetWindowSize(win, wwBuf, whBuf);
            SDLVideo.SDL_GetWindowSizeInPixels(win, fwBuf, fhBuf);

            mxPos = mxBuf.get(0);
            myPos = myBuf.get(0);
            relDx = dxBuf.get(0);
            relDy = dyBuf.get(0);
            winW = Math.max(1, wwBuf.get(0));
            winH = Math.max(1, whBuf.get(0));
            fbW  = Math.max(1, fwBuf.get(0));
            fbH  = Math.max(1, fhBuf.get(0));
        }

        if (this.voxelflow$quitRequested || this.window.shouldClose()) {
            System.out.println("[VoxelFlow][Mixin] stop(): window close requested");
            VoxelFlowNative.stoneSave();
            VoxelFlowNative.vkShutdown();
            this.stop();
            ci.cancel();
            return;
        }


        ByteBuffer keys = SDLKeyboard.SDL_GetKeyboardState();
        float scaleX = (float) fbW / (float) winW;
        float scaleY = (float) fbH / (float) winH;
        float mx = mxPos * scaleX;
        float my = myPos * scaleY;
        boolean lmbNow = (mouseMask & SDLMouse.SDL_BUTTON_LMASK) != 0;
        boolean rmbNow = (mouseMask & SDLMouse.SDL_BUTTON_RMASK) != 0;
        boolean mmbNow = (mouseMask & SDLMouse.SDL_BUTTON_MMASK) != 0;

        if (!this.voxelflow$inWorld) {
            this.voxelflow$setGrabbed(win, false);
            int rawDown = lmbNow ? 1 : 0;
            if (this.voxelflow$menuWaitRelease) {
                if (rawDown == 0) this.voxelflow$menuWaitRelease = false;
                rawDown = 0;
            }
            int action = VoxelFlowNative.gl46RenderMainMenu(fbW, fbH, mx, my, rawDown);
            if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_RETURN)) action = 2;
            if (action == 1) {
                System.out.println("[VoxelFlow][Mixin] stop(): menu action == 1");
                VoxelFlowNative.stoneSave();
                this.stop();
            } else if (action == 2) {
                int dirtL   = VoxelFlowAtlasCache.getLayerByName("block/dirt", -1);
                int cobbleL = VoxelFlowAtlasCache.getLayerByName("block/cobblestone", -1);
                int stoneL  = VoxelFlowAtlasCache.getLayerByName("block/stone", -1);
                boolean needDirectBlocks = VoxelFlowNative.vkIsActive() || (dirtL < 0 || cobbleL < 0 || stoneL < 0);
                if (needDirectBlocks) {
                    stoneL = 0; dirtL = 1; cobbleL = 2;
                }
                String savePath = this.gameDirectory.toPath().resolve("voxelflow_stone_world.bin").toAbsolutePath().toString();
                VoxelFlowNative.stoneInit(dirtL, cobbleL, stoneL, savePath);
                if (!this.voxelflow$spritesUploaded) { this.voxelflow$uploadMcBlockSprites(); this.voxelflow$spritesUploaded = true; }
                int[] stages = new int[10];
                for (int i = 0; i < 10; i++) {
                    stages[i] = needDirectBlocks ? (3 + i) : VoxelFlowAtlasCache.getLayerByName("block/destroy_stage_" + i, -1);
                }
                VoxelFlowNative.stoneSetDestroyStages(stages);
                int sandL  = needDirectBlocks ? 13 : VoxelFlowAtlasCache.getLayerByName("block/sand", 13);
                int torchL = needDirectBlocks ? 14 : VoxelFlowAtlasCache.getLayerByName("block/glowstone", 14);
                VoxelFlowNative.stoneSetExtraTex(sandL, torchL);
                this.voxelflow$uploadMcSkyTextures();
                this.voxelflow$inWorld = true;
                this.voxelflow$firstMouse = true;
                this.voxelflow$prevLmb = true;
                this.voxelflow$prevRmb = false;
                this.voxelflow$lastNs = System.nanoTime();
                this.voxelflow$setGrabbed(win, true);
            }
        } else {
            boolean focused = (SDLVideo.SDL_GetWindowFlags(win) & SDLVideo.SDL_WINDOW_INPUT_FOCUS) != 0L;
            if (!focused) {
                this.voxelflow$setGrabbed(win, false);
                this.voxelflow$firstMouse = true;
            } else {
                boolean escDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_ESCAPE);
                boolean escEdge = escDown && !this.voxelflow$prevEsc;
                this.voxelflow$prevEsc = escDown;
                if (escEdge) {
                    if (this.voxelflow$invOpen) {
                        this.voxelflow$invOpen = false;
                        this.voxelflow$openedFromWorld = false;
                        VoxelFlowNative.stoneCloseContainer();
                    } else if (this.voxelflow$devOpen) {
                        this.voxelflow$devOpen = false;
                    } else {
                        VoxelFlowNative.stoneSave();
                        this.voxelflow$inWorld = false;
                        this.voxelflow$setGrabbed(win, false);
                        if (!VoxelFlowNative.vkIsActive()) {
                            SDLVideo.SDL_GL_SwapWindow(win);
                        }
                        ci.cancel();
                        return;
                    }
                }
                boolean eDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_E);
                if (eDown && !this.voxelflow$prevE && !this.voxelflow$devOpen) {
                    this.voxelflow$invOpen = !this.voxelflow$invOpen;
                    if (!this.voxelflow$invOpen) VoxelFlowNative.stoneCloseContainer();
                    this.voxelflow$firstMouse = true;
                }
                this.voxelflow$prevE = eDown;

                boolean tildeDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_GRAVE);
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
                    this.voxelflow$setGrabbed(win, false);
                    VoxelFlowNative.stoneStep(dt, 0.0f, 0.0f, 0, 0, 0, 0, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                } else {
                    this.voxelflow$setGrabbed(win, true);
                    if (this.voxelflow$firstMouse) {
                        this.voxelflow$firstMouse = false;
                    } else {
                        this.voxelflow$yaw += relDx * 0.14f;
                        this.voxelflow$pitch += relDy * 0.14f;
                        if (this.voxelflow$pitch > 89.0f) this.voxelflow$pitch = 89.0f;
                        if (this.voxelflow$pitch < -89.0f) this.voxelflow$pitch = -89.0f;
                    }

                    for (int k = 0; k < 9; k++) {
                        if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_1 + k)) VoxelFlowNative.stoneSelect(k + 1);
                    }

                    VoxelFlowNative.stoneMineHold(lmbNow ? 1 : 0, dt);
                    if (rmbNow && !this.voxelflow$prevRmb) {
                        VoxelFlowNative.stonePlace();
                        if (VoxelFlowNative.stoneHasOpenContainer()) {
                            this.voxelflow$invOpen = true;
                            this.voxelflow$openedFromWorld = true;
                            this.voxelflow$firstMouse = true;
                            this.voxelflow$setGrabbed(win, false);
                        }
                    }
                    if (mmbNow && !this.voxelflow$prevMmb) VoxelFlowNative.stonePickBlock();
                    this.voxelflow$prevLmb = lmbNow;
                    this.voxelflow$prevRmb = rmbNow;
                    this.voxelflow$prevMmb = mmbNow;

                    float fwd = 0.0f, strafe = 0.0f;
                    if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_W)) fwd += 1.0f;
                    if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_S)) fwd -= 1.0f;
                    if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_D)) strafe += 1.0f;
                    if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_A)) strafe -= 1.0f;
                    int up   = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_SPACE) ? 1 : 0;
                    int down = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_LSHIFT) ? 1 : 0;
                    int fast = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_LCTRL) ? 1 : 0;
                    boolean vDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_V);
                    boolean qDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_Q);
                    int toggleFly = (vDown && !this.voxelflow$prevV) ? 1 : 0;
                    if (qDown && !this.voxelflow$prevQ) VoxelFlowNative.stoneThrowItem(this.voxelflow$yaw, this.voxelflow$pitch);
                    boolean lbDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_LEFTBRACKET);
                    boolean rbDown = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_RIGHTBRACKET);
                    if (lbDown && !this.voxelflow$prevLBrack) VoxelFlowNative.stoneCycleSlotBlock(-1);
                    if (rbDown && !this.voxelflow$prevRBrack) VoxelFlowNative.stoneCycleSlotBlock(1);
                    this.voxelflow$prevLBrack = lbDown;
                    this.voxelflow$prevRBrack = rbDown;
                    this.voxelflow$prevV = vDown;
                    this.voxelflow$prevQ = qDown;

                    VoxelFlowNative.stoneStep(dt, fwd, strafe, up, down, fast, toggleFly, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                }

                this.voxelflow$fpsFrames++;
                if (this.voxelflow$fpsNs == 0L) this.voxelflow$fpsNs = now;
                if (now - this.voxelflow$fpsNs >= 1_000_000_000L) {
                    this.voxelflow$curFps = this.voxelflow$fpsFrames;
                    this.voxelflow$fpsFrames = 0;
                    this.voxelflow$fpsNs = now;
                }
                if (!VoxelFlowNative.vkIsActive()) {
                    GL11.glViewport(0, 0, fbW, fbH);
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
                }

                VoxelFlowNative.stoneSetBlur((this.voxelflow$devOpen || this.voxelflow$invOpen) ? 1.0f : 0.0f);
                VoxelFlowNative.stoneDraw(fbW, fbH, this.voxelflow$yaw, this.voxelflow$pitch, rDist);
                VoxelFlowNative.stoneDrawHud(fbW, fbH, this.voxelflow$curFps);
                if (this.voxelflow$devOpen || this.voxelflow$invOpen) {
                    int lmb = lmbNow ? 1 : 0;
                    int rmb = rmbNow ? 1 : 0;
                    if (this.voxelflow$devOpen) VoxelFlowNative.gl46DrawDevTilde(fbW, fbH, mx, my, lmb);
                    else {
                        int shift = (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_LSHIFT) ||
                                     voxelflow$key(keys, SDLScancode.SDL_SCANCODE_RSHIFT)) ? 1 : 0;
                        int ctrl  = (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_LCTRL) ||
                                     voxelflow$key(keys, SDLScancode.SDL_SCANCODE_RCTRL)) ? 1 : 0;
                        boolean qNow = voxelflow$key(keys, SDLScancode.SDL_SCANCODE_Q);
                        int qEdge = (qNow && !this.voxelflow$prevInvQ) ? 1 : 0;
                        this.voxelflow$prevInvQ = qNow;
                        int numNow = -1;
                        for (int k = 0; k < 9; k++) {
                            if (voxelflow$key(keys, SDLScancode.SDL_SCANCODE_1 + k)) { numNow = k; break; }
                        }
                        int key1to9 = (numNow >= 0 && numNow != this.voxelflow$prevInvNum) ? numNow : -1;
                        this.voxelflow$prevInvNum = numNow;
                        VoxelFlowNative.gl46DrawInventory(fbW, fbH, mx, my, lmb, rmb, shift, ctrl, qEdge, key1to9);
                        if (this.voxelflow$openedFromWorld && !VoxelFlowNative.stoneHasOpenContainer()) {
                            this.voxelflow$invOpen = false;
                            this.voxelflow$openedFromWorld = false;
                            this.voxelflow$firstMouse = true;
                        }
                    }
                }
            }
        }

        if (VoxelFlowNative.vkIsActive()) {
            if (this.voxelflow$inWorld) VoxelFlowNative.vkEndWorldFrame();
        } else {
            SDLVideo.SDL_GL_SwapWindow(win);
        }
        int fpsCap = VoxelFlowNative.gl46GetFpsLimit();
        if (fpsCap > 0) {
            long targetNs = 1_000_000_000L / (long) fpsCap;
            long nowNs = System.nanoTime();
            if (this.voxelflow$frameStartNs != 0L) {
                long rem = targetNs - (nowNs - this.voxelflow$frameStartNs);
                if (rem > 1_500_000L) {
                    java.util.concurrent.locks.LockSupport.parkNanos(rem - 1_000_000L);
                }
                while (System.nanoTime() - this.voxelflow$frameStartNs < targetNs) {
                    Thread.onSpinWait();
                }
            }
            this.voxelflow$frameStartNs = System.nanoTime();
        } else {
            this.voxelflow$frameStartNs = 0L;
        }
        ci.cancel();
    }

    @Unique
    private boolean voxelflow$uploadSingleBlock16(net.minecraft.server.packs.resources.ResourceManager rm, String path, int layer) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    ByteBuffer buf = ByteBuffer.allocateDirect(16 * 16 * 4);
                    int w = img.getWidth(), h = img.getHeight();
                    /* Animated vertical strip textures (h > w): sample first 16x16 frame */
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
                    VoxelFlowNative.glUploadSpriteBC1(layer, buf, 16, 16);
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

    @Unique
    private void voxelflow$uploadFluidStrip16(net.minecraft.server.packs.resources.ResourceManager rm,
                                              String path, int baseLayer, int uiLayer, int numFrames,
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
                    VoxelFlowNative.glUploadSpriteBC1(baseLayer + f, buf, 16, 16);
                    if (f == 0 && uiLayer >= 0 && uiLayer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.glUploadSpriteBC1(uiLayer, buf, 16, 16);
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

    @Unique
    private boolean voxelflow$uploadEntitySubRect16(net.minecraft.server.packs.resources.ResourceManager rm,
                                                    String path, int rx, int ry, int rw, int rh,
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
                    VoxelFlowNative.glUploadSpriteBC1(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && this.voxelflow$uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    /** Composites 5px lid strip (y=14..18) + 10px base strip (y=33..42) into 16x16 without transparent border bleed. */
    @Unique
    private boolean voxelflow$uploadChestSideComposite16(net.minecraft.server.packs.resources.ResourceManager rm,
                                                         String path, int rx, int layer, String fallbackBlockPath) {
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
                    VoxelFlowNative.glUploadSpriteBC1(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && this.voxelflow$uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    /** Uploads a 16x16 flora texture with independent world tint and UI icon tint (preserves alpha for cutouts). */
    @Unique
    private boolean voxelflow$uploadFloraBlock16(net.minecraft.server.packs.resources.ResourceManager rm,
                                                 String path, int layer,
                                                 float wR, float wG, float wB,
                                                 float uR, float uG, float uB,
                                                 boolean forceOpaque, String fallbackPath) {
        try {
            Optional<Resource> res = rm.getResource(Identifier.withDefaultNamespace(path));
            if (res.isPresent()) {
                try (InputStream is = res.get().open(); NativeImage img = NativeImage.read(is)) {
                    int w = Math.max(1, img.getWidth());
                    int h = Math.max(1, img.getHeight());
                    int sampleH = Math.min(w, h); /* Use top 16x16 frame for animated strips */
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
                    VoxelFlowNative.glUploadSpriteBC1(layer, wBuf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        VoxelFlowNative.uiUploadIconTex(layer, uBuf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        if (fallbackPath != null && !fallbackPath.equals(path)) {
            return this.voxelflow$uploadFloraBlock16(rm, fallbackPath, layer, wR, wG, wB, uR, uG, uB, forceOpaque, null);
        }
        return false;
    }

    /** Composites 12px shulker lid side (y=16..27) + 4px base side (y=44..47) into 16x16 with zero transparent cutouts. */
    @Unique
    private boolean voxelflow$uploadShulkerSideComposite16(net.minecraft.server.packs.resources.ResourceManager rm,
                                                           String path, int layer, String fallbackBlockPath) {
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
                    VoxelFlowNative.glUploadSpriteBC1(layer, buf, 16, 16);
                    if (layer >= 0 && layer < 2048) {
                        buf.rewind();
                        VoxelFlowNative.uiUploadIconTex(layer, buf);
                    }
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return (fallbackBlockPath != null) && this.voxelflow$uploadSingleBlock16(rm, fallbackBlockPath, layer);
    }

    @Unique
    private void voxelflow$uploadMcBlockSprites() {
        var rm = Minecraft.getInstance().getResourceManager();
        int n = VoxelFlowNative.stoneGetPantryTexCount();
        int ok = 0;
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                String p = VoxelFlowNative.stoneGetPantryTexPath(i);
                if (p != null && !p.isEmpty() && this.voxelflow$uploadSingleBlock16(rm, p, i)) ok++;
            }
        }
        /* Always pin core layers 0..14 (guarantees stone/dirt/cobble/cracks/sand/glowstone never shift) */
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/stone.png", 0);
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/dirt.png", 1);
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/cobblestone.png", 2);
        for (int i = 0; i < 10; i++) {
            this.voxelflow$uploadSingleBlock16(rm, "textures/block/destroy_stage_" + i + ".png", 3 + i);
        }
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/sand.png", 13);
        this.voxelflow$uploadSingleBlock16(rm, "textures/block/glowstone.png", 14);
        /* 18 runtime 2/20 GRAVITY textures (layers 1000..1017) */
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
            this.voxelflow$uploadSingleBlock16(rm, "textures/block/" + gravTex[g] + ".png", 1000 + g);
        }
        /* Real Minecraft 16-frame animated fluid strips (layers 1024..1087) + UI icons (1020..1021) */
        this.voxelflow$uploadFluidStrip16(rm, "textures/block/water_still.png", 1024, 1020, 16, 0.24f, 0.50f, 0.95f);
        this.voxelflow$uploadFluidStrip16(rm, "textures/block/water_flow.png",  1040,   -1, 16, 0.24f, 0.50f, 0.95f);
        this.voxelflow$uploadFluidStrip16(rm, "textures/block/lava_still.png",  1056, 1021, 16, 1.00f, 1.00f, 1.00f);
        this.voxelflow$uploadFluidStrip16(rm, "textures/block/lava_flow.png",   1072,   -1, 16, 1.00f, 1.00f, 1.00f);
        /* 31 runtime 3/20 SHAPE textures (layers 1090..1120) */
        String[] shapeTex = {
            /* 7 Slabs */
            "oak_planks", "spruce_planks", "stone", "cobblestone", "stone_bricks", "bricks", "smooth_stone",
            /* 7 Stairs */
            "oak_planks", "spruce_planks", "stone", "cobblestone", "stone_bricks", "bricks", "quartz_block_side",
            /* 3 Fences */
            "oak_planks", "spruce_planks", "nether_bricks",
            /* 3 Walls */
            "cobblestone", "stone_bricks", "mossy_cobblestone",
            /* 6 Carpets */
            "white_wool", "red_wool", "blue_wool", "green_wool", "yellow_wool", "black_wool",
            /* 3 Trapdoors */
            "oak_trapdoor", "spruce_trapdoor", "iron_trapdoor",
            /* 2 Cutout Panes */
            "glass", "iron_bars"
        };
        for (int s = 0; s < shapeTex.length; s++) {
            this.voxelflow$uploadSingleBlock16(rm, "textures/block/" + shapeTex[s] + ".png", 1090 + s);
        }
        /* 54 runtime 4/20 CONTAINER textures (layers 1125..1178), repacking 64x64 entity atlases into 16x16 tiles */
        String[] shulkerColors = {
            "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
            "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"
        };
        for (int c = 0; c < shulkerColors.length; c++) {
            String spath = "textures/entity/shulker/shulker_" + shulkerColors[c] + ".png";
            String sfb   = "textures/block/" + shulkerColors[c] + "_concrete.png";
            this.voxelflow$uploadShulkerSideComposite16(rm, spath, 1125 + c, sfb);
            this.voxelflow$uploadEntitySubRect16(rm, spath, 16, 0, 16, 16, 1181 + c, sfb);
        }
        /* Chest (1141..1143 + 1179 latch) & Ender Chest (1144..1146 + 1180 latch) repacked from 64x64 entity/chest/*.png */
        this.voxelflow$uploadChestSideComposite16(rm, "textures/entity/chest/normal.png", 14, 1141, "textures/block/oak_planks.png");
        this.voxelflow$uploadChestSideComposite16(rm, "textures/entity/chest/normal.png",  0, 1142, "textures/block/oak_planks.png");
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/normal.png", 28,  0, 14, 14, 1143, "textures/block/oak_planks.png");
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/normal.png",  1,  1,  2,  4, 1179, "textures/block/iron_block.png");
        this.voxelflow$uploadChestSideComposite16(rm, "textures/entity/chest/ender.png",  14, 1144, "textures/block/obsidian.png");
        this.voxelflow$uploadChestSideComposite16(rm, "textures/entity/chest/ender.png",   0, 1145, "textures/block/obsidian.png");
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",  28,  0, 14, 14, 1146, "textures/block/obsidian.png");
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",   1,  1,  2,  4, 1180, "textures/block/gold_block.png");
        /* Hopper item UI icon (1197) + Open chest interior cavity top (1198 normal, 1199 ender) */
        this.voxelflow$uploadSingleBlock16(rm, "textures/item/hopper.png", 1197);
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/normal.png", 14, 19, 14, 14, 1198, "textures/block/dark_oak_planks.png");
        this.voxelflow$uploadEntitySubRect16(rm, "textures/entity/chest/ender.png",  14, 19, 14, 14, 1199, "textures/block/obsidian.png");
        /* Standard 16x16 workstation & container block textures (layers 1147..1178) */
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
            this.voxelflow$uploadSingleBlock16(rm, "textures/block/" + contBlockTex[ct] + ".png", 1147 + ct);
        }
        /* 47 runtime 5/20 FLORA & tree textures (layers 1200..1246) */
        /* Grayscale grass/fern/vine/sugar_cane: raw grayscale in world (vk_flora.vert tints), lush green in UI */
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/short_grass.png",       1200, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/tall_grass_bottom.png", 1201, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/short_grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/tall_grass_top.png",    1202, 1.0f, 1.0f, 1.0f, 0.475f, 0.753f, 0.353f, false, "textures/block/short_grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/fern.png",              1203, 1.0f, 1.0f, 1.0f, 0.380f, 0.660f, 0.300f, false, "textures/block/short_grass.png");
        String[] floraPlainTex = {
            "dandelion", "poppy", "blue_orchid", "red_tulip", "oxeye_daisy", "cornflower", "lily_of_the_valley",
            "red_mushroom", "brown_mushroom"
        };
        for (int f = 0; f < floraPlainTex.length; f++) {
            this.voxelflow$uploadFloraBlock16(rm, "textures/block/" + floraPlainTex[f] + ".png", 1204 + f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/dandelion.png");
        }
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/vine.png",              1213, 1.0f, 1.0f, 1.0f, 0.540f, 0.780f, 0.420f, false, "textures/block/short_grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/pale_hanging_moss.png", 1214, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/vine.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/firefly_bush.png",      1215, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/dandelion.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/farmland.png",          1216, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/dirt.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/farmland_moist.png",    1217, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/dirt.png");
        for (int st = 0; st < 8; st++) {
            this.voxelflow$uploadFloraBlock16(rm, "textures/block/wheat_stage" + st + ".png", 1218 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/wheat_stage7.png");
        }
        for (int st = 0; st < 4; st++) {
            this.voxelflow$uploadFloraBlock16(rm, "textures/block/carrots_stage" + st + ".png",  1226 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/carrots_stage3.png");
            this.voxelflow$uploadFloraBlock16(rm, "textures/block/potatoes_stage" + st + ".png", 1230 + st, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/potatoes_stage3.png");
        }
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/sugar_cane.png",        1234, 1.0f, 1.0f, 1.0f, 0.540f, 0.780f, 0.420f, false, "textures/block/short_grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/cactus_side.png",       1235, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/green_wool.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/cactus_top.png",        1236, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/green_wool.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/bamboo_stalk.png",      1237, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/sugar_cane.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/oak_sapling.png",       1238, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/short_grass.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/birch_sapling.png",     1239, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/oak_sapling.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/spruce_sapling.png",    1240, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/oak_sapling.png");
        /* Pre-tinted leaves (1241..1243) & tree logs (1244..1246) */
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/oak_leaves.png",        1241, 0.420f, 0.710f, 0.271f, 0.420f, 0.710f, 0.271f, true, "textures/block/green_wool.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/birch_leaves.png",      1242, 0.502f, 0.655f, 0.333f, 0.502f, 0.655f, 0.333f, true, "textures/block/green_wool.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/spruce_leaves.png",     1243, 0.337f, 0.541f, 0.337f, 0.337f, 0.541f, 0.337f, true, "textures/block/green_wool.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/oak_log.png",           1244, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/oak_planks.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/birch_log.png",         1245, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/birch_planks.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/spruce_log.png",        1246, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true, "textures/block/spruce_planks.png");
        /* 16 runtime 6/20 LIGHT textures (layers 1248..1263) */
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/torch.png",                 1248, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/soul_torch.png",            1249, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/torch.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/redstone_torch.png",        1250, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/torch.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/lantern.png",               1251, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/soul_lantern.png",          1252, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/lantern.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/candle_lit.png",            1253, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/candle.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/campfire_log_lit.png",      1254, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/oak_log.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/campfire_fire.png",         1255, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/soul_campfire_fire.png",    1256, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/block/campfire_fire.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/sea_lantern.png",           1257, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/shroomlight.png",           1258, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/jack_o_lantern.png",        1259, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/redstone_lamp_on.png",      1260, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/ochre_froglight_side.png",  1261, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/verdant_froglight_side.png",1262, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/glowstone.png");
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/pumpkin_side.png",          1263, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/oak_planks.png");
        /* 12 runtime 7/20 FLUID_BUCKET textures (layers 1264..1275) */
        this.voxelflow$uploadFloraBlock16(rm, "textures/block/powder_snow.png",           1264, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true,  "textures/block/snow.png");
        String[] bucketItems = {
            "bucket", "water_bucket", "lava_bucket", "powder_snow_bucket", "milk_bucket",
            "cod_bucket", "salmon_bucket", "pufferfish_bucket", "tropical_fish_bucket", "axolotl_bucket", "tadpole_bucket"
        };
        for (int b = 0; b < bucketItems.length; b++) {
            this.voxelflow$uploadFloraBlock16(rm, "textures/item/" + bucketItems[b] + ".png", 1265 + b, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/item/bucket.png");
        }
        /* 7 runtime 9/20 TOOL_HARVEST base textures (layers 1280..1286) */
        String[] toolBaseItems = {
            "wooden_pickaxe", "wooden_axe", "wooden_shovel", "wooden_hoe",
            "shears", "brush", "flint_and_steel"
        };
        for (int ti = 0; ti < toolBaseItems.length; ti++) {
            this.voxelflow$uploadFloraBlock16(rm, "textures/item/" + toolBaseItems[ti] + ".png", 1280 + ti, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false, "textures/item/wooden_pickaxe.png");
        }
        /* Upload 4 classes x 6 vanilla templates (wood=-1, iron=0, diamond=1, netherite=2, stone=3, gold=5) for proportional alloy pixel-swapping */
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
        /* 36 runtime 8A/20 REDSTONE textures (layers 1296..1331): item icons + tinted dust + full 2-high doors */
        String[][] rsTex = {
            { "textures/item/redstone.png",                "textures/block/redstone_block.png" }, // 1296 (UI icon)
            { "textures/block/redstone_block.png",         "textures/block/stone.png" },          // 1297
            { "textures/block/redstone_torch_off.png",     "textures/block/redstone_torch.png" }, // 1298 (OFF)
            { "textures/block/redstone_torch.png",         "textures/block/torch.png" },          // 1299 (ON)
            { "textures/item/repeater.png",                "textures/block/repeater.png" },       // 1300 (UI icon)
            { "textures/block/repeater_on.png",            "textures/block/repeater.png" },       // 1301
            { "textures/item/comparator.png",              "textures/block/comparator.png" },     // 1302 (UI icon)
            { "textures/block/comparator_on.png",          "textures/block/comparator.png" },     // 1303
            { "textures/block/lever.png",                  "textures/block/oak_planks.png" },     // 1304
            { "textures/block/stone.png",                  "textures/block/cobblestone.png" },    // 1305
            { "textures/block/oak_planks.png",             "textures/block/oak_log.png" },        // 1306
            { "textures/block/observer_front.png",         "textures/block/cobblestone.png" },    // 1307
            { "textures/block/observer_back.png",          "textures/block/observer_front.png" }, // 1308
            { "textures/block/observer_side.png",          "textures/block/cobblestone.png" },    // 1309
            { "textures/block/piston_top.png",             "textures/block/oak_planks.png" },     // 1310
            { "textures/block/piston_top_sticky.png",      "textures/block/piston_top.png" },     // 1311
            { "textures/block/piston_side.png",            "textures/block/cobblestone.png" },    // 1312
            { "textures/item/iron_door.png",               "textures/block/iron_door_top.png" },  // 1313 (UI icon)
            { "textures/block/tnt_side.png",               "textures/block/redstone_block.png" }, // 1314
            { "textures/block/tnt_top.png",                "textures/block/tnt_side.png" },       // 1315
            { "textures/block/daylight_detector_top.png",  "textures/block/oak_planks.png" },     // 1316
            { "textures/block/target_side.png",            "textures/block/hay_block_side.png" }, // 1317
            { "textures/block/tripwire_hook.png",          "textures/block/iron_block.png" },     // 1318
            { "textures/block/note_block.png",             "textures/block/oak_planks.png" },     // 1319
            { "textures/block/redstone_lamp.png",          "textures/block/glowstone.png" },      // 1320
            { "textures/block/redstone_dust_dot.png",      "textures/block/redstone_block.png" }, // 1321 (dot OFF dark red)
            { "textures/block/redstone_dust_dot.png",      "textures/block/redstone_block.png" }, // 1322 (dot ON bright red)
            { "textures/block/redstone_dust_line0.png",    "textures/block/redstone_block.png" }, // 1323 (line OFF dark red)
            { "textures/block/redstone_dust_line0.png",    "textures/block/redstone_block.png" }, // 1324 (line ON bright red)
            { "textures/item/oak_door.png",                "textures/block/oak_door_top.png" },   // 1325 (UI icon)
            { "textures/block/iron_door_bottom.png",       "textures/block/iron_block.png" },     // 1326
            { "textures/block/iron_door_top.png",          "textures/block/iron_block.png" },     // 1327
            { "textures/block/oak_door_bottom.png",        "textures/block/oak_planks.png" },     // 1328
            { "textures/block/oak_door_top.png",           "textures/block/oak_planks.png" },     // 1329
            { "textures/block/repeater.png",               "textures/block/stone.png" },          // 1330 (world block OFF)
            { "textures/block/comparator.png",             "textures/block/stone.png" }           // 1331 (world block OFF)
        };
        for (int ri = 0; ri < rsTex.length; ri++) {
            boolean opaque = (ri == 1 || (ri >= 11 && ri <= 16) || ri == 18 || ri == 19 || ri == 20 || ri == 21 || ri == 23 || ri == 24 || ri == 30 || ri == 32);
            float tr = 1.0f, tg = 1.0f, tb = 1.0f;
            if (ri == 25 || ri == 27) { tr = 0.42f; tg = 0.02f; tb = 0.02f; }      /* Unpowered dark crimson dust */
            else if (ri == 26 || ri == 28) { tr = 1.00f; tg = 0.14f; tb = 0.04f; } /* Powered bright scarlet dust */
            this.voxelflow$uploadFloraBlock16(rm, rsTex[ri][0], 1296 + ri, tr, tg, tb, tr, tg, tb, opaque, rsTex[ri][1]);
        }
        System.out.println("[VoxelFlow][Pantry] Uploaded " + ok + "/" + n + " cube + 18 gravity + 31 shapes + 29 containers + 47 flora + 16 light + 12 buckets + 7 tools + 20 redstone (blocks=" + VoxelFlowNative.stoneGetBlockCount() + ")");
    }

    @Unique
    private void voxelflow$uploadMcDirtBg() {
        try {
            var rm = Minecraft.getInstance().getResourceManager();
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

    @Unique
    private void voxelflow$uploadMcSkyTextures() {
        try {
            var rm = Minecraft.getInstance().getResourceManager();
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
