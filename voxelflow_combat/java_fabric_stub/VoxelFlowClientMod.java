package com.voxelflow.fabric.client;

import com.mojang.blaze3d.platform.InputConstants;
import com.mojang.blaze3d.vertex.PoseStack;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.fabric.api.client.event.lifecycle.v1.ClientTickEvents;
import net.fabricmc.fabric.api.client.keybinding.v1.KeyBindingHelper;
import net.fabricmc.fabric.api.client.networking.v1.ClientPlayConnectionEvents;
import net.fabricmc.fabric.api.client.rendering.v1.HudRenderCallback;
import net.fabricmc.fabric.api.client.rendering.v1.WorldRenderContext;
import net.fabricmc.fabric.api.client.rendering.v1.WorldRenderEvents;
import net.minecraft.client.KeyMapping;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.network.chat.Component;
import net.minecraft.util.Mth;
import net.minecraft.world.phys.BlockHitResult;
import net.minecraft.world.phys.Vec3;
import org.joml.Matrix4f;
import org.lwjgl.glfw.GLFW;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public final class VoxelFlowClientMod implements ClientModInitializer {
    private static long lastAnimNs = 0L;
    private static long usePulseUntilNs = 0L;
    private static final ByteBuffer VP_BUF = ByteBuffer.allocateDirect(64).order(ByteOrder.LITTLE_ENDIAN);
    private static final Matrix4f VP_TMP = new Matrix4f();
    private static final ByteBuffer BENCH_BUF = ByteBuffer.allocateDirect(24).order(ByteOrder.LITTLE_ENDIAN);

    public static final KeyMapping DEV_CONSOLE_KEY = new KeyMapping(
            "key.voxelflow.dev_console", InputConstants.Type.KEYSYM, GLFW.GLFW_KEY_GRAVE_ACCENT, "key.categories.voxelflow");
    public static final KeyMapping COMBAT_MODE_KEY = new KeyMapping(
            "key.voxelflow.combat_mode", InputConstants.Type.KEYSYM, GLFW.GLFW_KEY_RIGHT_ALT, "key.categories.voxelflow");
    public static final KeyMapping PICKUP_KEY = new KeyMapping(
            "key.voxelflow.pickup_weapon", InputConstants.Type.KEYSYM, GLFW.GLFW_KEY_F, "key.categories.voxelflow");
    public static final KeyMapping DROP_KEY = new KeyMapping(
            "key.voxelflow.drop_weapon", InputConstants.Type.KEYSYM, GLFW.GLFW_KEY_G, "key.categories.voxelflow");
    public static final KeyMapping COMBAT_INV_KEY = new KeyMapping(
            "key.voxelflow.combat_inventory", InputConstants.Type.KEYSYM, GLFW.GLFW_KEY_TAB, "key.categories.voxelflow");

    public static void triggerUsePulse() {
        usePulseUntilNs = System.nanoTime() + 260_000_000L;
    }

    public static void stepPlayerAnim(Minecraft mc, float dt, long nowNs) {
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

    public static float consumeAnimDt(long nowNs) {
        float dt = (lastAnimNs == 0L) ? 0.016f : Math.min(0.05f, Math.max(0.0005f, (nowNs - lastAnimNs) * 1e-9f));
        lastAnimNs = nowNs;
        return dt;
    }

    @Override
    public void onInitializeClient() {
        KeyBindingHelper.registerKeyBinding(DEV_CONSOLE_KEY);
        KeyBindingHelper.registerKeyBinding(COMBAT_MODE_KEY);
        KeyBindingHelper.registerKeyBinding(PICKUP_KEY);
        KeyBindingHelper.registerKeyBinding(DROP_KEY);
        KeyBindingHelper.registerKeyBinding(COMBAT_INV_KEY);

        ClientTickEvents.START_CLIENT_TICK.register(VoxelFlowClientMod::onClientTickPre);
        ClientTickEvents.END_CLIENT_TICK.register(VoxelFlowClientMod::onClientTickPost);
        WorldRenderEvents.AFTER_ENTITIES.register(VoxelFlowClientMod::onAfterEntities);
        HudRenderCallback.EVENT.register((gg, tickCounter) -> onRenderHud(gg));
        ClientPlayConnectionEvents.DISCONNECT.register((handler, client) -> VoxelFlowNative.worldReset());
    }

    private static void drainKey(KeyMapping km) {
        if (km == null) return;
        km.setDown(false);
        while (km.consumeClick()) {}
    }

    private static void onClientTickPre(Minecraft mc) {
        if (!VoxelFlowNative.invIsCombatMode() || mc.player == null) return;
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

    private static void onClientTickPost(Minecraft mc) {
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

    private static void onAfterEntities(WorldRenderContext ctx) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.player == null || mc.level == null) return;

        long nowNs = System.nanoTime();
        float dt = (lastAnimNs == 0L) ? 0.016f : Math.min(0.05f, Math.max(0.0005f, (nowNs - lastAnimNs) * 1e-9f));
        VoxelFlowNative.invStepGround(dt);

        Vec3 cam = ctx.camera().getPosition();
        if (mc.options.getCameraType().isFirstPerson() && !(mc.screen instanceof VoxelFlowCombatInventoryScreen)) {
            lastAnimNs = nowNs;
            stepPlayerAnim(mc, dt, nowNs);

            float pt = ctx.tickCounter().getGameTimeDeltaPartialTick(true);
            double px = Mth.lerp(pt, mc.player.xo, mc.player.getX()) - cam.x;
            double py = Mth.lerp(pt, mc.player.yo, mc.player.getY()) - cam.y;
            double pz = Mth.lerp(pt, mc.player.zo, mc.player.getZ()) - cam.z;

            float yawRad = (float) Math.toRadians(mc.player.getYRot());
            double fwdX = -Math.sin(yawRad);
            double fwdZ = Math.cos(yawRad);
            boolean isCrouch = (mc.player.isCrouching() || mc.player.isShiftKeyDown() || mc.options.keyShift.isDown());
            double bodyOffsetBack = isCrouch ? -0.32 : -0.28;
            double bodyOffsetY = isCrouch ? -0.20 : -0.08;

            PoseStack ps = ctx.matrixStack();
            if (ps != null) {
                ps.pushPose();
                ps.translate(px + fwdX * bodyOffsetBack, py + bodyOffsetY, pz + fwdZ * bodyOffsetBack);
                int light = LevelRenderer.getLightColor(mc.level, mc.player.blockPosition());
                var bufSrc = mc.renderBuffers().bufferSource();
                VoxelFlowPlayerRenderer.renderLiving(mc.player, pt, ps, bufSrc, light, false);
                bufSrc.endBatch();
                ps.popPose();
            }
        }

        VP_TMP.set(ctx.projectionMatrix()).mul(ctx.positionMatrix());
        VP_BUF.clear();
        VP_TMP.get(0, VP_BUF);
        if (VoxelFlowNative.invGetGroundCount() > 0) {
            VoxelFlowNative.gl46RenderGroundItems(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z);
        }
        VoxelFlowNative.gl46RenderDuelists(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z);
        if (VoxelFlowNative.renderBenchIsEnabled()) {
            var look = ctx.camera().getLookVector();
            VoxelFlowNative.renderBenchDraw(VP_BUF, (float) cam.x, (float) cam.y, (float) cam.z,
                    look.x(), look.y(), look.z());
        }
    }

    private static void onRenderHud(GuiGraphics gg) {
        if (!VoxelFlowNative.renderBenchIsEnabled()) return;
        Minecraft mc = Minecraft.getInstance();
        VoxelFlowNative.renderBenchGetStats(BENCH_BUF);
        int sections = BENCH_BUF.getInt(4);
        int faces = BENCH_BUF.getInt(8);
        float meshMs = BENCH_BUF.getFloat(12);
        float vramMb = BENCH_BUF.getFloat(16);
        float drawMs = BENCH_BUF.getFloat(20);

        long usedMb = (Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory()) >> 20;
        long maxMb = Runtime.getRuntime().maxMemory() >> 20;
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
}
