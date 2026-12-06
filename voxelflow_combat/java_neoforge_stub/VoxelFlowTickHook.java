package com.voxelflow.neoforge;

import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.server.MinecraftServer;
import net.minecraft.world.level.storage.LevelResource;
import net.neoforged.bus.api.SubscribeEvent;
import net.neoforged.neoforge.event.level.LevelEvent;
import net.neoforged.neoforge.event.server.ServerStartedEvent;
import net.neoforged.neoforge.event.server.ServerStoppingEvent;
import net.neoforged.neoforge.event.tick.ServerTickEvent;

import java.nio.file.Path;

public final class VoxelFlowTickHook {
    private static Path invSavePath = null;

    @SubscribeEvent
    public static void onServerStarted(ServerStartedEvent event) {
        String simdBackend = VoxelFlowNative.initWorld(20.0f, 500);
        System.out.println("[VoxelFlow] C11 Core initialized. Active SIMD: " + simdBackend);
        invSavePath = event.getServer().getWorldPath(LevelResource.ROOT).resolve("voxelflow_inv.bin");
        VoxelFlowNative.invLoad(invSavePath.toAbsolutePath().toString());
    }

    @SubscribeEvent
    public static void onLevelSave(LevelEvent.Save event) {
        if (!event.getLevel().isClientSide() && invSavePath != null) {
            VoxelFlowNative.invSave(invSavePath.toAbsolutePath().toString());
        }
    }

    @SubscribeEvent
    public static void onServerStopping(ServerStoppingEvent event) {
        if (invSavePath != null) {
            VoxelFlowNative.invSave(invSavePath.toAbsolutePath().toString());
        }
    }

    @SubscribeEvent
    public static void onServerPostTick(ServerTickEvent.Post event) {
        MinecraftServer server = event.getServer();
        float mcTickRate = server.tickRateManager().tickrate();
        VoxelFlowNative.setTimeScale(mcTickRate / 20.0f);
        VoxelFlowNative.stepTick();
        float px = 0.0f, pz = 0.0f;
        var players = server.getPlayerList().getPlayers();
        if (!players.isEmpty()) {
            px = (float) players.get(0).getX();
            pz = (float) players.get(0).getZ();
        }
        VoxelFlowNative.duelistTick(0.05f, px, pz);
    }
}
