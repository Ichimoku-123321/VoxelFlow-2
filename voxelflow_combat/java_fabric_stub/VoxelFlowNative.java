package com.voxelflow.nativebridge;

import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

public final class VoxelFlowNative {
    static {
        loadNative();
    }

    private static void loadNative() {
        String os = System.getProperty("os.name", "").toLowerCase();
        String resPath = os.contains("win")
                ? "/natives/windows-x86_64/voxelflow.dll"
                : "/natives/linux-x86_64/libvoxelflow.so";
        String suffix = os.contains("win") ? ".dll" : ".so";

        try (InputStream in = VoxelFlowNative.class.getResourceAsStream(resPath)) {
            if (in != null) {
                Path tmp = Files.createTempFile("voxelflow_native_", suffix);
                tmp.toFile().deleteOnExit();
                Files.copy(in, tmp, StandardCopyOption.REPLACE_EXISTING);
                System.load(tmp.toAbsolutePath().toString());
                return;
            }
        } catch (IOException e) {
            throw new RuntimeException("[VoxelFlow] Failed to extract native library " + resPath, e);
        }
        System.loadLibrary("voxelflow");
    }

    private VoxelFlowNative() {}

    public static native String initWorld(float baseTps, int maxRewindMs);
    public static native void   setTimeScale(float scale);
    public static native int    forgeWeapon(int weaponClass, int[] ores7, int existingId);
    public static native int    readWeaponSpec(int weaponId, ByteBuffer out32Bytes);
    public static native int    spawnEntity(float x, float y, float z, float stamMax, float manaMax, int wpnId, int flags);
    public static native int    loadAiWeights(String path);
    public static native int    applyInputDirect(ByteBuffer direct20Bytes);
    public static native int    readEntityStateDirect(int entityId, ByteBuffer out32Bytes);
    public static native void   stepTick();
    public static native int    bakeSwordSurface(int weaponClass, int[] ores7, ByteBuffer outQuadsDirect, int maxQuads, ByteBuffer outIcon64Direct);
    public static native int    getOreColor(int material, int shade);
    public static native void   applyPosePreset(int presetId);
    public static native void   setBoneCtrl(int boneIdx, float rx, float ry, float rz, float slideU, float slideV, float stretchY);
    public static native int    getBoneCtrl(int boneIdx, ByteBuffer out24Bytes);
    public static native int    evalPlayerPose(ByteBuffer out240Bytes);
    public static native int    invToggleCombatMode();
    public static native boolean invIsCombatMode();
    public static native int    invSelectSlot(int slotIdx);
    public static native int    invGetActiveSlot();
    public static native int    invSpawnFromForge(int weaponClass, int[] ores7, String name, float px, float py, float pz, float yawDeg);
    public static native int    invDropActive(float px, float py, float pz, float yawDeg);
    public static native int    invPickupNearest(float px, float py, float pz);
    public static native void   invStepGround(float dt);
    public static native int    invGetGroundCount();
    public static native void   gl46RenderGroundItems(ByteBuffer vp16Direct, float camX, float camY, float camZ);
    public static native int    invSwapSlots(int a, int b);
    public static native boolean invIsSlotOccupied(int slotIdx);
    public static native int    invGetSlotClass(int slotIdx);
    public static native String invGetSlotName(int slotIdx);
    public static native void   gl46RenderCombatInventory(int fbW, int fbH, float normMx, float normMy, float timeSec, int hoveredSlot);
    public static native int    invSave(String path);
    public static native int    invLoad(String path);
    public static native int    invGetSlotOres(int slotIdx, int[] out7);
    public static native int    duelistSpawn(float x, float y, float z, float yawDeg);
    public static native void   duelistClear();
    public static native void   duelistTick(float tickDt, float playerX, float playerZ);
    public static native void   gl46RenderDuelists(ByteBuffer vp16Direct, float camX, float camY, float camZ);
    public static native int    renderBenchToggle(float ox, float oy, float oz);
    public static native boolean renderBenchIsEnabled();
    public static native void   renderBenchDraw(ByteBuffer vp16Direct, float cx, float cy, float cz, float dx, float dy, float dz);
    public static native void   renderBenchGetStats(ByteBuffer out24Bytes);
    public static native int    glInitWorldRenderer(int maxFaces, int maxSections, int texSize, int texLayers);
    public static native int    glUploadSpriteBC1(int layer, ByteBuffer rgbaDirect, int width, int height);
    public static native boolean worldHasSection(int sx, int sy, int sz);
    public static native void   worldInvalidateSection(int sx, int sy, int sz);
    public static native int    worldMeshAndUpload(int sx, int sy, int sz, ByteBuffer packedInputDirect);
    public static native void   worldDrawSolid(ByteBuffer vp16Direct, float camX, float camY, float camZ,
                                               float dirX, float dirY, float dirZ,
                                               float fogR, float fogG, float fogB, float timeOfDay, float renderDistBlocks);
    public static native void   worldReset();
    public static native int    worldGetSectionCount();
    public static native int    worldGetFaceCount();
    public static native int    vxInit();
    public static native void   vxSetBlockTextures(int grass, int dirt, int stone, int sand, int glow, int wood);
    public static native void   vxStep(float dt, float fwd, float strafe, int jump, int crouch, int toggleFly,
                                       float yawDeg, float pitchDeg, int renderDistChunks);
    public static native void   vxBreakBlock();
    public static native void   vxPlaceBlock();
    public static native void   vxSelectBlock(int blkId);
    public static native void   vxDraw(ByteBuffer vp16Direct, float dirX, float dirY, float dirZ,
                                       float timeOfDay, float renderDistBlocks);
    public static native void   vxGetStats(ByteBuffer out68Bytes);
    public static native int    gl46RenderMainMenu(int fbW, int fbH, float mx, float my, int mouseDown);
    public static native void   stoneInit(int dirtTex, int cobbleTex, int stoneTex, String savePath);
    public static native void   stoneSetDestroyStages(int[] stages10);
    public static native void   stoneSave();
    public static native void   stoneBreak();
    public static native void   stonePlace();
    public static native void   stoneSelect(int slot1to3);
    public static native void   stoneStep(float dt, float fwd, float strafe, int up, int down, int fast, int toggleFly,
                                          float yawDeg, float pitchDeg, int renderDistChunks);
    public static native void   stoneThrowItem(float yawDeg, float pitchDeg);
    public static native void   stoneDraw(int fbW, int fbH, float yawDeg, float pitchDeg, int renderDistChunks);
    public static native void   stoneDrawHud(int fbW, int fbH, int fps);
    public static native int    stoneIsGlOk();
    public static native void   stoneUploadSkyTextures(ByteBuffer sunRgba32Direct, ByteBuffer moonRgba32Direct);
    public static native void   stoneGetSkyClear(float[] out3);
    public static native void   gl46DrawDevTilde(int fbW, int fbH, float mx, float my, int mouseDown);
    public static native void   stoneSetBlur(float amount);
    public static native void   gl46SetUiCfgPath(String path);
    public static native void   gl46AddScroll(float dy);
    public static native void   uiUploadDirtTex(ByteBuffer rgba16Direct);
    public static native void   uiUploadIconTex(int layer, ByteBuffer rgba16Direct);
    public static native void   gl46DrawInventory(int fbW, int fbH, float mx, float my, int lmb, int rmb, int shift, int ctrl, int qEdge, int key1to9);
    public static native void   stoneScrollSlot(int delta);
    public static native void   setAnimMode(int mode);
    public static native int    getAnimMode();
    public static native float  getAnimStamina();
    public static native void   stepLiveAnim(float dt, float vx, float vy, float vz,
                                             float yawDeg, float pitchDeg,
                                             boolean onGround, boolean sprinting,
                                             boolean crouching, boolean swinging,
                                             boolean hasTarget, float tx, float ty, float tz);

    public static ByteBuffer allocInputBuffer() {
        return ByteBuffer.allocateDirect(20).order(ByteOrder.LITTLE_ENDIAN);
    }

    public static ByteBuffer allocStateBuffer() {
        return ByteBuffer.allocateDirect(32).order(ByteOrder.LITTLE_ENDIAN);
    }

    public static void packInput(ByteBuffer buf, int entityId, int clientTick,
                                 short flagsLow, byte moveDir, byte blockSector,
                                 short qx, short qy, short qz, byte actionBits) {
        buf.clear();
        buf.putInt(entityId);
        buf.putInt(clientTick);
        buf.putShort(flagsLow);
        buf.put(moveDir);
        buf.put(blockSector);
        buf.putShort(qx);
        buf.putShort(qy);
        buf.putShort(qz);
        buf.put(actionBits);
        buf.put((byte) 0);
        buf.flip();
    }
}
