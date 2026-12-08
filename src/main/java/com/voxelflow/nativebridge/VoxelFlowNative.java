package com.voxelflow.nativebridge;

import java.io.IOException;
import java.io.InputStream;
import java.lang.foreign.AddressLayout;
import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

public final class VoxelFlowNative {
    private static final Linker LINKER = Linker.nativeLinker();
    private static final SymbolLookup LIB = loadNative();

    private static SymbolLookup loadNative() {
        String os = System.getProperty("os.name", "").toLowerCase();
        boolean isWin = os.contains("win");
        String libFile = isWin ? "voxelflow.dll" : "libvoxelflow.so";
        String resPath = isWin ? "/natives/windows-x86_64/voxelflow.dll" : "/natives/linux-x86_64/libvoxelflow.so";
        String suffix = isWin ? ".dll" : ".so";

        try (InputStream in = VoxelFlowNative.class.getResourceAsStream(resPath)) {
            if (in != null) {
                Path tmp = Files.createTempFile("voxelflow_native_", suffix);
                tmp.toFile().deleteOnExit();
                Files.copy(in, tmp, StandardCopyOption.REPLACE_EXISTING);
                return SymbolLookup.libraryLookup(tmp, Arena.global());
            }
        } catch (IOException e) {
            throw new RuntimeException("[VoxelFlow][FFM] Failed to extract native library " + resPath, e);
        }

        Path local = Path.of(libFile).toAbsolutePath();
        if (Files.exists(local)) {
            return SymbolLookup.libraryLookup(local, Arena.global());
        }
        return SymbolLookup.libraryLookup(libFile, Arena.global());
    }

    private static MethodHandle downcall(String name, FunctionDescriptor desc) {
        MemorySegment sym = LIB.find(name)
                .orElseThrow(() -> new UnsatisfiedLinkError("[VoxelFlow][FFM] Missing C symbol: " + name));
        return LINKER.downcallHandle(sym, desc);
    }

    private static MemorySegment segOf(ByteBuffer buf) {
        return (buf != null) ? MemorySegment.ofBuffer(buf) : MemorySegment.NULL;
    }

    private static final ValueLayout.OfInt    C_INT    = ValueLayout.JAVA_INT;
    private static final ValueLayout.OfFloat  C_FLOAT  = ValueLayout.JAVA_FLOAT;
    private static final ValueLayout.OfByte   C_BYTE   = ValueLayout.JAVA_BYTE;
    private static final ValueLayout.OfShort  C_SHORT  = ValueLayout.JAVA_SHORT;
    private static final ValueLayout.OfLong   C_LONG   = ValueLayout.JAVA_LONG;
    private static final AddressLayout        C_PTR    = ValueLayout.ADDRESS;

    /* --- C11 Function Handles (Zero-JNI Panama FFM) --- */
    private static final MethodHandle MH_VK_INIT = downcall("vf_vk_init",
            FunctionDescriptor.of(C_INT, C_LONG, C_INT, C_INT));
    private static final MethodHandle MH_VK_IS_ACTIVE = downcall("vf_vk_is_active",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_VK_END_WORLD_FRAME = downcall("vf_vk_end_world_frame",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_VK_SHUTDOWN = downcall("vf_vk_shutdown",
            FunctionDescriptor.ofVoid());

    private static final MethodHandle MH_WORLD_GL_INIT = downcall("vf_world_gl_init",
            FunctionDescriptor.of(C_INT, C_INT, C_INT));
    private static final MethodHandle MH_WORLD_GL_RESET = downcall("vf_world_gl_reset",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_GL_UPLOAD_SPRITE_BC1 = downcall("vf_world_gl_upload_sprite_bc1",
            FunctionDescriptor.of(C_INT, C_INT, C_PTR, C_INT, C_INT));

    private static final MethodHandle MH_GL46_RENDER_MAIN_MENU = downcall("vf_gl46_render_main_menu",
            FunctionDescriptor.of(C_INT, C_INT, C_INT, C_FLOAT, C_FLOAT, C_INT));
    private static final MethodHandle MH_GL46_DRAW_HUD = downcall("vf_gl46_draw_hud",
            FunctionDescriptor.ofVoid(C_INT, C_INT, C_INT, C_FLOAT, C_FLOAT, C_FLOAT, C_INT, C_INT, C_INT));
    private static final MethodHandle MH_GL46_DRAW_DEV_TILDE = downcall("vf_gl46_draw_dev_tilde",
            FunctionDescriptor.ofVoid(C_INT, C_INT, C_FLOAT, C_FLOAT, C_INT, C_PTR, C_PTR));
    private static final MethodHandle MH_GL46_SET_UI_CFG_PATH = downcall("vf_gl46_set_ui_cfg_path",
            FunctionDescriptor.ofVoid(C_PTR));
    private static final MethodHandle MH_GL46_GET_FPS_LIMIT = downcall("vf_gl46_get_fps_limit",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_GL46_ADD_SCROLL = downcall("vf_gl46_add_scroll",
            FunctionDescriptor.ofVoid(C_FLOAT));
    private static final MethodHandle MH_GL46_DRAW_INVENTORY = downcall("vf_gl46_draw_inventory",
            FunctionDescriptor.ofVoid(C_INT, C_INT, C_FLOAT, C_FLOAT, C_INT, C_INT, C_INT, C_INT, C_INT, C_INT));

    private static final MethodHandle MH_UI_UPLOAD_DIRT_TEX = downcall("vf_ui_upload_dirt_tex",
            FunctionDescriptor.ofVoid(C_PTR));
    private static final MethodHandle MH_UI_UPLOAD_ICON_TEX = downcall("vf_ui_upload_icon_tex",
            FunctionDescriptor.ofVoid(C_INT, C_PTR));

    private static final MethodHandle MH_STONE_INIT = downcall("vf_stone_init",
            FunctionDescriptor.ofVoid(C_SHORT, C_SHORT, C_SHORT, C_PTR));
    private static final MethodHandle MH_STONE_SET_DESTROY_STAGES = downcall("vf_stone_set_destroy_stages",
            FunctionDescriptor.ofVoid(C_PTR));
    private static final MethodHandle MH_STONE_SET_EXTRA_TEX = downcall("vf_stone_set_extra_tex",
            FunctionDescriptor.ofVoid(C_SHORT, C_SHORT));
    private static final MethodHandle MH_STONE_SAVE = downcall("vf_stone_save",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_BREAK = downcall("vf_stone_break",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_MINE_HOLD = downcall("vf_stone_mine_hold",
            FunctionDescriptor.ofVoid(C_INT, C_FLOAT));
    private static final MethodHandle MH_STONE_PLACE = downcall("vf_stone_place",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_HAS_OPEN_CONTAINER = downcall("vf_stone_has_open_container",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_CLOSE_CONTAINER = downcall("vf_stone_close_container",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_PICK_BLOCK = downcall("vf_stone_pick_block",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_TOGGLE_CREATIVE = downcall("vf_stone_toggle_creative",
            FunctionDescriptor.ofVoid());
    private static final MethodHandle MH_STONE_SELECT = downcall("vf_stone_select",
            FunctionDescriptor.ofVoid(C_INT));
    private static final MethodHandle MH_STONE_SCROLL_SLOT = downcall("vf_stone_scroll_slot",
            FunctionDescriptor.ofVoid(C_INT));
    private static final MethodHandle MH_STONE_CYCLE_SLOT_BLOCK = downcall("vf_stone_cycle_slot_block",
            FunctionDescriptor.ofVoid(C_INT));
    private static final MethodHandle MH_STONE_GET_BLOCK_COUNT = downcall("vf_stone_get_block_count",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_GET_BLOCK_NAME = downcall("vf_stone_get_block_name",
            FunctionDescriptor.of(C_PTR, C_SHORT));
    private static final MethodHandle MH_STONE_GET_PANTRY_TEX_COUNT = downcall("vf_stone_get_pantry_tex_count",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_GET_PANTRY_TEX_PATH = downcall("vf_stone_get_pantry_tex_path",
            FunctionDescriptor.of(C_PTR, C_INT));
    private static final MethodHandle MH_STONE_STEP = downcall("vf_stone_step",
            FunctionDescriptor.ofVoid(C_FLOAT, C_FLOAT, C_FLOAT, C_INT, C_INT, C_INT, C_INT, C_FLOAT, C_FLOAT, C_INT));
    private static final MethodHandle MH_STONE_THROW_ITEM = downcall("vf_stone_throw_item",
            FunctionDescriptor.ofVoid(C_FLOAT, C_FLOAT));
    private static final MethodHandle MH_STONE_DRAW = downcall("vf_stone_draw",
            FunctionDescriptor.ofVoid(C_INT, C_INT, C_FLOAT, C_FLOAT, C_INT));
    private static final MethodHandle MH_STONE_GET_POS = downcall("vf_stone_get_pos",
            FunctionDescriptor.ofVoid(C_PTR));
    private static final MethodHandle MH_STONE_GET_SEC_COUNT = downcall("vf_stone_get_sec_count",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_IS_GL_OK = downcall("vf_stone_is_gl_ok",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_GET_SELECTED = downcall("vf_stone_get_selected",
            FunctionDescriptor.of(C_INT));
    private static final MethodHandle MH_STONE_UPLOAD_TOOL_TMPL = downcall("vf_stone_upload_tool_template",
            FunctionDescriptor.ofVoid(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
    private static final MethodHandle MH_STONE_UPLOAD_SKY = downcall("vf_stone_upload_sky_textures",
            FunctionDescriptor.ofVoid(C_PTR, C_PTR));
    private static final MethodHandle MH_STONE_GET_TIME_U = downcall("vf_stone_get_time_u",
            FunctionDescriptor.of(C_FLOAT));
    private static final MethodHandle MH_STONE_SET_TIME_U = downcall("vf_stone_set_time_u",
            FunctionDescriptor.ofVoid(C_FLOAT));
    private static final MethodHandle MH_STONE_GET_TIME_SCALE = downcall("vf_stone_get_time_scale",
            FunctionDescriptor.of(C_FLOAT));
    private static final MethodHandle MH_STONE_SET_TIME_SCALE = downcall("vf_stone_set_time_scale",
            FunctionDescriptor.ofVoid(C_FLOAT));
    private static final MethodHandle MH_STONE_GET_SKY_CLEAR = downcall("vf_stone_get_sky_clear",
            FunctionDescriptor.ofVoid(C_PTR));
    private static final MethodHandle MH_STONE_SET_BLUR = downcall("vf_stone_set_blur",
            FunctionDescriptor.ofVoid(C_FLOAT));

    private static final MethodHandle MH_DUELIST_TICK = downcall("vf_duelist_tick",
            FunctionDescriptor.ofVoid(C_FLOAT, C_FLOAT, C_FLOAT));
    private static final MethodHandle MH_INV_SAVE = downcall("vf_inv_save",
            FunctionDescriptor.of(C_INT, C_PTR));
    private static final MethodHandle MH_INV_LOAD = downcall("vf_inv_load",
            FunctionDescriptor.of(C_INT, C_PTR));

    private VoxelFlowNative() {}

    public static int vkInit(long sdlWinPtr, int fbW, int fbH) {
        try { return (int) MH_VK_INIT.invokeExact(sdlWinPtr, fbW, fbH); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static boolean vkIsActive() {
        try { return ((int) MH_VK_IS_ACTIVE.invokeExact()) != 0; }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void vkEndWorldFrame() {
        try { MH_VK_END_WORLD_FRAME.invokeExact(); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void vkShutdown() {
        try { MH_VK_SHUTDOWN.invokeExact(); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static String initWorld(float baseTps, int maxRewindMs) {
        return "Java 25 FFM (Zero-JNI)";
    }

    public static void setTimeScale(float scale) {}
    public static void stepTick() {}

    public static void duelistTick(float tickDt, float playerX, float playerZ) {
        try { MH_DUELIST_TICK.invokeExact(tickDt, playerX, playerZ); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int invSave(String path) {
        if (path == null) return -1;
        try (Arena a = Arena.ofConfined()) {
            return (int) MH_INV_SAVE.invokeExact(a.allocateFrom(path));
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int invLoad(String path) {
        if (path == null) return -1;
        try (Arena a = Arena.ofConfined()) {
            return (int) MH_INV_LOAD.invokeExact(a.allocateFrom(path));
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int glInitWorldRenderer(int maxFaces, int maxSections, int texSize, int texLayers) {
        try { return (int) MH_WORLD_GL_INIT.invokeExact(texSize, texLayers); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void worldReset() {
        try { MH_WORLD_GL_RESET.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int glUploadSpriteBC1(int layer, ByteBuffer rgbaDirect, int width, int height) {
        try { return (int) MH_GL_UPLOAD_SPRITE_BC1.invokeExact(layer, segOf(rgbaDirect), width, height); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int gl46RenderMainMenu(int fbW, int fbH, float mx, float my, int mouseDown) {
        try { return (int) MH_GL46_RENDER_MAIN_MENU.invokeExact(fbW, fbH, mx, my, mouseDown); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneInit(int dirtTex, int cobbleTex, int stoneTex, String savePath) {
        try (Arena a = Arena.ofConfined()) {
            MemorySegment p = (savePath != null) ? a.allocateFrom(savePath) : MemorySegment.NULL;
            MH_STONE_INIT.invokeExact((short) dirtTex, (short) cobbleTex, (short) stoneTex, p);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneSetDestroyStages(int[] stages10) {
        if (stages10 == null || stages10.length < 10) return;
        try (Arena a = Arena.ofConfined()) {
            MH_STONE_SET_DESTROY_STAGES.invokeExact(a.allocateFrom(C_INT, stages10));
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneSetExtraTex(int sandTex, int torchTex) {
        try { MH_STONE_SET_EXTRA_TEX.invokeExact((short) sandTex, (short) torchTex); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneSave() {
        try { MH_STONE_SAVE.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneBreak() {
        try { MH_STONE_BREAK.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneMineHold(int lmbDown, float dt) {
        try { MH_STONE_MINE_HOLD.invokeExact(lmbDown, dt); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stonePlace() {
        try { MH_STONE_PLACE.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }
    public static boolean stoneHasOpenContainer() {
        try { return ((int) MH_STONE_HAS_OPEN_CONTAINER.invokeExact()) != 0; } catch (Throwable t) { return false; }
    }
    public static void stoneCloseContainer() {
        try { MH_STONE_CLOSE_CONTAINER.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stonePickBlock() {
        try { MH_STONE_PICK_BLOCK.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneToggleCreative() {
        try { MH_STONE_TOGGLE_CREATIVE.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneSelect(int slot1to9) {
        try { MH_STONE_SELECT.invokeExact(slot1to9); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneScrollSlot(int delta) {
        try { MH_STONE_SCROLL_SLOT.invokeExact(delta); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneCycleSlotBlock(int delta) {
        try { MH_STONE_CYCLE_SLOT_BLOCK.invokeExact(delta); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int stoneGetBlockCount() {
        try { return (int) MH_STONE_GET_BLOCK_COUNT.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static String stoneGetBlockName(int blkId) {
        try {
            MemorySegment seg = (MemorySegment) MH_STONE_GET_BLOCK_NAME.invokeExact((short) blkId);
            return seg.equals(MemorySegment.NULL) ? "" : seg.reinterpret(256).getString(0);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int stoneGetPantryTexCount() {
        try { return (int) MH_STONE_GET_PANTRY_TEX_COUNT.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static String stoneGetPantryTexPath(int idx) {
        try {
            MemorySegment seg = (MemorySegment) MH_STONE_GET_PANTRY_TEX_PATH.invokeExact(idx);
            return seg.equals(MemorySegment.NULL) ? null : seg.reinterpret(256).getString(0);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneStep(float dt, float fwd, float strafe, int up, int down, int fast, int toggleFly,
                                 float yawDeg, float pitchDeg, int renderDistChunks) {
        try { MH_STONE_STEP.invokeExact(dt, fwd, strafe, up, down, fast, toggleFly, yawDeg, pitchDeg, renderDistChunks); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneThrowItem(float yawDeg, float pitchDeg) {
        try { MH_STONE_THROW_ITEM.invokeExact(yawDeg, pitchDeg); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneDraw(int fbW, int fbH, float yawDeg, float pitchDeg, int renderDistChunks) {
        try { MH_STONE_DRAW.invokeExact(fbW, fbH, yawDeg, pitchDeg, renderDistChunks); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneDrawHud(int fbW, int fbH, int fps) {
        try (Arena a = Arena.ofConfined()) {
            MemorySegment pos = a.allocate(C_FLOAT, 3);
            MH_STONE_GET_POS.invokeExact(pos);
            float px = pos.getAtIndex(C_FLOAT, 0);
            float py = pos.getAtIndex(C_FLOAT, 1);
            float pz = pos.getAtIndex(C_FLOAT, 2);
            int secs = (int) MH_STONE_GET_SEC_COUNT.invokeExact();
            int glOk = (int) MH_STONE_IS_GL_OK.invokeExact();
            int sel  = (int) MH_STONE_GET_SELECTED.invokeExact();
            MH_GL46_DRAW_HUD.invokeExact(fbW, fbH, fps, px, py, pz, secs, glOk, sel);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneUploadToolTemplate(int toolClass, int matSlot, ByteBuffer rgba16Direct) {
        try { MH_STONE_UPLOAD_TOOL_TMPL.invokeExact(toolClass, matSlot, segOf(rgba16Direct)); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }
    public static void stoneUploadSkyTextures(ByteBuffer sunRgba32Direct, ByteBuffer moonRgba32Direct) {
        try { MH_STONE_UPLOAD_SKY.invokeExact(segOf(sunRgba32Direct), segOf(moonRgba32Direct)); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneGetSkyClear(float[] out3) {
        if (out3 == null || out3.length < 3) return;
        try (Arena a = Arena.ofConfined()) {
            MemorySegment rgb = a.allocate(C_FLOAT, 3);
            MH_STONE_GET_SKY_CLEAR.invokeExact(rgb);
            out3[0] = rgb.getAtIndex(C_FLOAT, 0);
            out3[1] = rgb.getAtIndex(C_FLOAT, 1);
            out3[2] = rgb.getAtIndex(C_FLOAT, 2);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void gl46DrawDevTilde(int fbW, int fbH, float mx, float my, int mouseDown) {
        try (Arena a = Arena.ofConfined()) {
            MemorySegment uSeg = a.allocateFrom(C_FLOAT, (float) MH_STONE_GET_TIME_U.invokeExact());
            MemorySegment sSeg = a.allocateFrom(C_FLOAT, (float) MH_STONE_GET_TIME_SCALE.invokeExact());
            MH_GL46_DRAW_DEV_TILDE.invokeExact(fbW, fbH, mx, my, mouseDown, uSeg, sSeg);
            MH_STONE_SET_TIME_U.invokeExact(uSeg.get(C_FLOAT, 0));
            MH_STONE_SET_TIME_SCALE.invokeExact(sSeg.get(C_FLOAT, 0));
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void stoneSetBlur(float amount) {
        try { MH_STONE_SET_BLUR.invokeExact(amount); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void gl46SetUiCfgPath(String path) {
        try (Arena a = Arena.ofConfined()) {
            MemorySegment p = (path != null) ? a.allocateFrom(path) : MemorySegment.NULL;
            MH_GL46_SET_UI_CFG_PATH.invokeExact(p);
        } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static int gl46GetFpsLimit() {
        try { return (int) MH_GL46_GET_FPS_LIMIT.invokeExact(); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void gl46AddScroll(float dy) {
        try { MH_GL46_ADD_SCROLL.invokeExact(dy); } catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void uiUploadDirtTex(ByteBuffer rgba16Direct) {
        try { MH_UI_UPLOAD_DIRT_TEX.invokeExact(segOf(rgba16Direct)); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void uiUploadIconTex(int layer, ByteBuffer rgba16Direct) {
        try { MH_UI_UPLOAD_ICON_TEX.invokeExact(layer, segOf(rgba16Direct)); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static void gl46DrawInventory(int fbW, int fbH, float mx, float my, int lmb, int rmb, int shift, int ctrl, int qEdge, int key1to9) {
        try { MH_GL46_DRAW_INVENTORY.invokeExact(fbW, fbH, mx, my, lmb, rmb, shift, ctrl, qEdge, key1to9); }
        catch (Throwable t) { throw new RuntimeException(t); }
    }

    public static ByteBuffer allocInputBuffer() {
        return ByteBuffer.allocateDirect(20).order(ByteOrder.LITTLE_ENDIAN);
    }
}
