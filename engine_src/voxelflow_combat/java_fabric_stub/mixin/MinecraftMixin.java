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
                this.voxelflow$uploadMcBlockSprites();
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
                    if (rmbNow && !this.voxelflow$prevRmb) VoxelFlowNative.stonePlace();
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
                    if (layer >= 0 && layer < 1024) {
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
                    if (f == 0 && uiLayer >= 0 && uiLayer < 1024) {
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
        System.out.println("[VoxelFlow][Pantry] Uploaded " + ok + "/" + n + " cube + 18 gravity + glowstone + water/lava (blocks=" + VoxelFlowNative.stoneGetBlockCount() + ")");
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
