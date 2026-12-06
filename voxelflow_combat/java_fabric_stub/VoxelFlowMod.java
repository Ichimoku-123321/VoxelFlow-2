package com.voxelflow.fabric;

import com.voxelflow.nativebridge.VoxelFlowNative;
import net.fabricmc.api.ModInitializer;
import net.fabricmc.fabric.api.event.lifecycle.v1.ServerEntityEvents;
import net.fabricmc.fabric.api.event.lifecycle.v1.ServerLifecycleEvents;
import net.fabricmc.fabric.api.event.lifecycle.v1.ServerTickEvents;
import net.minecraft.server.MinecraftServer;
import net.minecraft.world.entity.FlyingMob;
import net.minecraft.world.entity.NeutralMob;
import net.minecraft.world.entity.ambient.AmbientCreature;
import net.minecraft.world.entity.animal.FlyingAnimal;
import net.minecraft.world.entity.animal.allay.Allay;
import net.minecraft.world.entity.boss.enderdragon.EnderDragon;
import net.minecraft.world.entity.boss.wither.WitherBoss;
import net.minecraft.world.entity.monster.Enemy;
import net.minecraft.world.entity.monster.Shulker;
import net.minecraft.world.entity.monster.Vex;
import net.minecraft.world.entity.npc.AbstractVillager;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.level.storage.LevelResource;

import java.nio.file.Path;

public final class VoxelFlowMod implements ModInitializer {
    public static final String MOD_ID = "voxelflow";
    private static Path invSavePath = null;

    @Override
    public void onInitialize() {
        ServerLifecycleEvents.SERVER_STARTED.register(server -> {
            String simdBackend = VoxelFlowNative.initWorld(20.0f, 500);
            System.out.println("[VoxelFlow] C11 Core initialized (Fabric). Active SIMD: " + simdBackend);
            invSavePath = server.getWorldPath(LevelResource.ROOT).resolve("voxelflow_inv.bin");
            VoxelFlowNative.invLoad(invSavePath.toAbsolutePath().toString());
        });

        ServerLifecycleEvents.BEFORE_SAVE.register((server, flush, force) -> {
            if (invSavePath != null) {
                VoxelFlowNative.invSave(invSavePath.toAbsolutePath().toString());
            }
        });

        ServerLifecycleEvents.SERVER_STOPPING.register(server -> {
            if (invSavePath != null) {
                VoxelFlowNative.invSave(invSavePath.toAbsolutePath().toString());
            }
        });

        ServerTickEvents.END_SERVER_TICK.register(VoxelFlowMod::onServerTick);

        ServerEntityEvents.ENTITY_LOAD.register((entity, world) -> {
            if (entity instanceof Player) return;
            if (entity instanceof Enemy
                    || entity instanceof NeutralMob
                    || entity instanceof FlyingMob
                    || entity instanceof FlyingAnimal
                    || entity instanceof AmbientCreature
                    || entity instanceof Vex
                    || entity instanceof Allay
                    || entity instanceof Shulker
                    || entity instanceof EnderDragon
                    || entity instanceof WitherBoss
                    || entity instanceof AbstractVillager) {
                entity.discard();
            }
        });
    }

    private static void onServerTick(MinecraftServer server) {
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
