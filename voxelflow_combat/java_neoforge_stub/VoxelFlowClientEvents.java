package com.voxelflow.neoforge.client;

import com.mojang.blaze3d.platform.InputConstants;
import com.mojang.blaze3d.vertex.PoseStack;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.inventory.InventoryScreen;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.network.chat.Component;
import net.minecraft.util.Mth;
import net.minecraft.world.phys.BlockHitResult;
import net.minecraft.world.phys.HitResult;
import net.minecraft.world.phys.Vec3;
import net.neoforged.bus.api.SubscribeEvent;
import net.neoforged.neoforge.client.event.ClientTickEvent;
import net.neoforged.neoforge.client.event.ClientPlayerNetworkEvent;
import net.neoforged.neoforge.client.event.InputEvent;
import net.neoforged.neoforge.client.event.RegisterKeyMappingsEvent;
import net.neoforged.neoforge.client.event.RenderGuiLayerEvent;
import net.neoforged.neoforge.client.event.RenderHandEvent;
import net.neoforged.neoforge.client.event.RenderLevelStageEvent;
import net.neoforged.neoforge.client.event.RenderLivingEvent;
import net.neoforged.neoforge.client.event.RenderPlayerEvent;
import net.neoforged.neoforge.client.event.ScreenEvent;
import net.neoforged.neoforge.client.gui.VanillaGuiLayers;
import org.joml.Matrix4f;
import org.lwjgl.glfw.GLFW;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public final class VoxelFlowClientEvents {
    private static long lastAnimNs = 0L;
    private static long usePulseUntilNs = 0L;
    private static final ByteBuffer VP_BUF = ByteBuffer.allocateDirect(64).order(ByteOrder.LITTLE_ENDIAN);
    private static final Matrix4f VP_TMP = new Matrix4f();
    private static final ByteBuffer BENCH_BUF = ByteBuffer.allocateDirect(24).order(ByteOrder.LITTLE_ENDIAN);

    public static final KeyMapping DEV_CONSOLE_KEY = new KeyMapping(
            "key.voxelflow.dev_console",
            InputConstants.Type.KEYSYM,
            GLFW.GLFW_KEY_GRAVE_ACCENT,
            "key.categories.voxelflow"
    );

    public static final KeyMapping COMBAT_MODE_KEY = new KeyMapping(
            "key.voxelflow.combat_mode",
            InputConstants.Type.KEYSYM,
            GLFW.GLFW_KEY_RIGHT_ALT,
            "key.categories.voxelflow"
    );

    public static final KeyMapping PICKUP_KEY = new KeyMapping(
            "key.voxelflow.pickup_weapon",
            InputConstants.Type.KEYSYM,
            GLFW.GLFW_KEY_F,
            "key.categories.voxelflow"
    );

    public static final KeyMapping DROP_KEY = new KeyMapping(
            "key.voxelflow.drop_weapon",
            InputConstants.Type.KEYSYM,
            GLFW.GLFW_KEY_G,
            "key.categories.voxelflow"
    );

    public static final KeyMapping COMBAT_INV_KEY = new KeyMapping(
            "key.voxelflow.combat_inventory",
            InputConstants.Type.KEYSYM,
            GLFW.GLFW_KEY_TAB,
            "key.categories.voxelflow"
    );

    public static void onRegisterKeys(RegisterKeyMappingsEvent event) {
        event.register(DEV_CONSOLE_KEY);
        event.register(COMBAT_MODE_KEY);
        event.register(PICKUP_KEY);
        event.register(DROP_KEY);
        event.register(COMBAT_INV_KEY);
    }

    @SubscribeEvent
    public static void onRenderGuiPre(RenderGuiLayerEvent.Pre event) {
        if (event.getName().equals(VanillaGuiLayers.PLAYER_HEALTH)) {
            event.setCanceled(true);
            return;
        }
        /* In Combat Mode, suppress vanilla hotbar completely */
        if (VoxelFlowNative.invIsCombatMode() && event.getName().equals(VanillaGuiLayers.HOTBAR)) {
            event.setCanceled(true);
        }
    }


    @SubscribeEvent
    public static void onRenderGuiPost(RenderGuiLayerEvent.Post event) {
        if (!event.getName().equals(VanillaGuiLayers.HOTBAR)) return;
        if (!VoxelFlowNative.renderBenchIsEnabled()) return;
        Minecraft mc = Minecraft.getInstance();
        VoxelFlowNative.renderBenchGetStats(BENCH_BUF);
        int sections = BENCH_BUF.getInt(4);
        int faces    = BENCH_BUF.getInt(8);
        float meshMs = BENCH_BUF.getFloat(12);
        float vramMb = BENCH_BUF.getFloat(16);
        float drawMs = BENCH_BUF.getFloat(20);

        long usedMb = (Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory()) >> 20;
        long maxMb  = Runtime.getRuntime().maxMemory() >> 20;
        var gg = event.getGuiGraphics();
        int x = mc.getWindow().getGuiScaledWidth() - 255;
        int y = 8;
        gg.fill(x - 6, y - 4, x + 248, y + 62, 0xD00D0E13);
        gg.fill(x - 6, y - 4, x + 248, y - 3, 0xFFD4AF37);
        gg.drawString(mc.font, "GL 4.6 AZDO Stress Benchmark (1 Draw Call)", x, y, 0xFFD4AF37);
        gg.drawString(mc.font, String.format("MC FPS: %d | JVM Heap: %d / %d MB", mc.getFps(), usedMb, maxMb), x, y + 13, 0xFFFFFFFF);
        gg.drawString(mc.font, String.format("Секций: %d | Граней: %,d", sections, faces), x, y + 25, 0xFF7CE8A6);
        gg.drawString(mc.font, String.format("C11 Мешинг: %.2f ms | VRAM SSBO: %.2f MB", meshMs, vramMb), x, y + 37, 0xFFA0C8FF);
        gg.drawString(mc.font, String.format("GL4.6 MultiDrawIndirect: %.3f ms (1 call)", drawMs), x, y + 49, 0xFFFFD080);
    }

    @SubscribeEvent
    public static void onRenderHand(RenderHandEvent event) {
        event.setCanceled(true);
    }

    @SubscribeEvent
    public static void onRenderPlayerPre(RenderPlayerEvent.Pre event) {
        Minecraft mc = Minecraft.getInstance();
        if (event.getEntity() == mc.player && !mc.options.getCameraType().isFirstPerson()) {
            long nowNs = System.nanoTime();
            float dt = (lastAnimNs == 0L) ? 0.016f : Math.min(0.05f, Math.max(0.0005f, (nowNs - lastAnimNs) * 1e-9f));
            lastAnimNs = nowNs;

            float vx = (float) ((mc.player.getX() - mc.player.xo) * 20.0);
            float vy = (float) ((mc.player.getY() - mc.player.yo) * 20.0);
            float vz = (float) ((mc.player.getZ() - mc.player.zo) * 20.0);
            boolean hasBlock = mc.hitResult instanceof BlockHitResult;
            float tx = 0, ty = 0, tz = 0;
            if (hasBlock) {
                Vec3 loc = ((BlockHitResult) mc.hitResult).getLocation();
                tx = (float) (loc.x - mc.player.getX());
                ty = (float) (loc.y - mc.player.getY());
                tz = (float) (loc.z - mc.player.getZ());
            }
            VoxelFlowNative.stepLiveAnim(
                    dt, vx, vy, vz,
                    mc.player.getYRot(), mc.player.getXRot(),
                    mc.player.onGround(), mc.player.isSprinting(),
                    (mc.player.isCrouching() || mc.player.isShiftKeyDown() || mc.options.keyShift.isDown()),
                    mc.player.swinging || (nowNs < usePulseUntilNs) || (mc.gameMode != null && mc.gameMode.isDestroying()),
                    hasBlock, tx, ty, tz
            );
        }
        event.setCanceled(true);
        VoxelFlowPlayerRenderer.renderLiving(
                event.getEntity(), event.getPartialTick(),
                event.getPoseStack(), event.getMultiBufferSource(),
                event.getPackedLight(), true
        );
    }

    @SubscribeEvent
    public static void onRenderLivingPre(RenderLivingEvent.Pre<?, ?> event) {
        event.setCanceled(true);
        VoxelFlowPlayerRenderer.renderLiving(
                event.getEntity(), event.getPartialTick(),
                event.getPoseStack(), event.getMultiBufferSource(),
                event.getPackedLight(), true
        );
    }

    @SubscribeEvent
    public static void onRenderLevelStage(RenderLevelStageEvent event) {
        if (event.getStage() != RenderLevelStageEvent.Stage.AFTER_ENTITIES) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null || mc.level == null) return;

        long nowNs = System.nanoTime();
        float dt = (lastAnimNs == 0L) ? 0.016f : Math.min(0.05f, Math.max(0.0005f, (nowNs - lastAnimNs) * 1e-9f));

        /* Step C11 ground weapon physics */
        VoxelFlowNative.invStepGround(dt);

        Vec3 cam = event.getCamera().getPosition();
        if (mc.options.getCameraType().isFirstPerson() && !(mc.screen instanceof VoxelFlowCombatInventoryScreen)) {
            lastAnimNs = nowNs;
            float vx = (float) ((mc.player.getX() - mc.player.xo) * 20.0);
            float vy = (float) ((mc.player.getY() - mc.player.yo) * 20.0);
            float vz = (float) ((mc.player.getZ() - mc.player.zo) * 20.0);
            boolean hasBlock = mc.hitResult instanceof BlockHitResult;
            float tx = 0, ty = 0, tz = 0;
            if (hasBlock) {
                Vec3 loc = ((BlockHitResult) mc.hitResult).getLocation();
                tx = (float) (loc.x - mc.player.getX());
                ty = (float) (loc.y - mc.player.getY());
                tz = (float) (loc.z - mc.player.getZ());
            }
            VoxelFlowNative.stepLiveAnim(
                    dt, vx, vy, vz,
                    mc.player.getYRot(), mc.player.getXRot(),
                    mc.player.onGround(), mc.player.isSprinting(),
                    (mc.player.isCrouching() || mc.player.isShiftKeyDown() || mc.options.keyShift.isDown()),
                    mc.player.swinging || (nowNs < usePulseUntilNs) || (mc.gameMode != null && mc.gameMode.isDestroying()),
                    hasBlock, tx, ty, tz
            );

            float pt = event.getPartialTick().getGameTimeDeltaPartialTick(true);
            double px = Mth.lerp(pt, mc.player.xo, mc.player.getX()) - cam.x;
            double py = Mth.lerp(pt, mc.player.yo, mc.player.getY()) - cam.y;
            double pz = Mth.lerp(pt, mc.player.zo, mc.player.getZ()) - cam.z;

            float yawRad = (float) Math.toRadians(mc.player.getYRot());
            double fwdX = -Math.sin(yawRad);
            double fwdZ =  Math.cos(yawRad);
            boolean isCrouch = (mc.player.isCrouching() || mc.player.isShiftKeyDown() || mc.options.keyShift.isDown());
            double bodyOffsetBack = isCrouch ? -0.32 : -0.28;
            double bodyOffsetY    = isCrouch ? -0.20 : -0.08;

            PoseStack ps = event.getPoseStack();
            ps.pushPose();
            ps.translate(px + fwdX * bodyOffsetBack, py + bodyOffsetY, pz + fwdZ * bodyOffsetBack);
            int light = LevelRenderer.getLightColor(mc.level, mc.player.blockPosition());
            var bufSrc = mc.renderBuffers().bufferSource();
            VoxelFlowPlayerRenderer.renderLiving(mc.player, pt, ps, bufSrc, light, false);
            bufSrc.endBatch();
            ps.popPose();
        }

        /* Render all C11 ground weapons & test combat duelists directly via OpenGL 4.6 DSA */
        VP_TMP.set(event.getProjectionMatrix()).mul(event.getModelViewMatrix());
        VP_BUF.clear();
        VP_TMP.get(0, VP_BUF);
        if (VoxelFlowNative.invGetGroundCount() > 0) {
            VoxelFlowNative.gl46RenderGroundItems(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z);
        }
        VoxelFlowNative.gl46RenderDuelists(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z);
        if (VoxelFlowNative.renderBenchIsEnabled()) {
            var look = event.getCamera().getLookVector();
            VoxelFlowNative.renderBenchDraw(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z,
                    look.x(), look.y(), look.z());
        }
    }

    @SubscribeEvent
    public static void onClickInput(InputEvent.InteractionKeyMappingTriggered event) {
        /* In Combat Mode, hijack ALL vanilla clicks (no mining/placing/interacting) */
        if (VoxelFlowNative.invIsCombatMode()) {
            event.setSwingHand(false);
            event.setCanceled(true);
            return;
        }
        if (event.isUseItem()) {
            usePulseUntilNs = System.nanoTime() + 260_000_000L;
            return;
        }
        if (!event.isAttack()) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.hitResult == null || mc.hitResult.getType() != HitResult.Type.BLOCK) {
            event.setSwingHand(false);
            event.setCanceled(true);
        }
    }

    @SubscribeEvent
    public static void onKeyInput(InputEvent.Key event) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null || mc.screen != null || event.getAction() != GLFW.GLFW_PRESS) return;
        if (VoxelFlowNative.invIsCombatMode()) {
            if (event.getKey() == GLFW.GLFW_KEY_1) VoxelFlowNative.invSelectSlot(0);
            else if (event.getKey() == GLFW.GLFW_KEY_2) VoxelFlowNative.invSelectSlot(1);
            else if (event.getKey() == GLFW.GLFW_KEY_3) VoxelFlowNative.invSelectSlot(2);
        }
    }


    @SubscribeEvent
    public static void onScreenOpening(ScreenEvent.Opening event) {
        if (!VoxelFlowNative.invIsCombatMode()) return;
        /* In Combat Mode, block vanilla inventory/advancements/etc. (allow Pause & ~ console) */
        var scr = event.getNewScreen();
        if (scr instanceof InventoryScreen) {
            event.setCanceled(true);
        }
    }

    private static void drainKey(KeyMapping km) {
        if (km == null) return;
        km.setDown(false);
        while (km.consumeClick()) {}
    }

    @SubscribeEvent
    public static void onClientTickPre(ClientTickEvent.Pre event) {
        if (!VoxelFlowNative.invIsCombatMode()) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null) return;
        /* Drain ALL vanilla action/inventory/hotbar keys in Combat Mode so E, Q, F, 1-9 belong 100% to C11 */
        drainKey(mc.options.keyInventory);
        drainKey(mc.options.keyDrop);
        drainKey(mc.options.keySwapOffhand);
        drainKey(mc.options.keyPickItem);
        drainKey(mc.options.keyAdvancements);
        drainKey(mc.options.keySocialInteractions);
        for (KeyMapping hot : mc.options.keyHotbarSlots) {
            drainKey(hot);
        }
    }

    @SubscribeEvent
    public static void onClientTick(ClientTickEvent.Post event) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null) return;

        while (DEV_CONSOLE_KEY.consumeClick()) {
            if (mc.screen instanceof VoxelFlowAdminScreen) {
                mc.setScreen(null);
            } else {
                mc.setScreen(new VoxelFlowAdminScreen());
            }
        }
        while (COMBAT_MODE_KEY.consumeClick()) {
            int on = VoxelFlowNative.invToggleCombatMode();
            mc.player.displayClientMessage(Component.literal(
                    on != 0 ? "§c[VoxelFlow] БОЕВОЙ РЕЖИМ ВКЛ (Слот " + (VoxelFlowNative.invGetActiveSlot() + 1) + ")"
                            : "§7[VoxelFlow] Мирный режим"), true);
        }
        while (PICKUP_KEY.consumeClick()) {
            int slot = VoxelFlowNative.invPickupNearest(
                    (float) mc.player.getX(), (float) mc.player.getY(), (float) mc.player.getZ());
            if (slot >= 0) {
                mc.player.displayClientMessage(Component.literal("§aПодобрано в C11-слот " + (slot + 1)), true);
            }
        }
        while (COMBAT_INV_KEY.consumeClick()) {
            if (VoxelFlowNative.invIsCombatMode()) {
                if (mc.screen instanceof VoxelFlowCombatInventoryScreen) {
                    mc.setScreen(null);
                } else {
                    mc.setScreen(new VoxelFlowCombatInventoryScreen());
                }
            }
        }
        while (DROP_KEY.consumeClick()) {
            int gi = VoxelFlowNative.invDropActive(
                    (float) mc.player.getX(), (float) mc.player.getY(), (float) mc.player.getZ(), mc.player.getYRot());
            if (gi >= 0) {
                mc.player.displayClientMessage(Component.literal("§eВыброшено из активного слота"), true);
            }
        }
    }

    @SubscribeEvent
    public static void onClientLogout(ClientPlayerNetworkEvent.LoggingOut event) {
        VoxelFlowNative.worldReset();
    }
}
