package com.voxelflow.neoforge;

import net.minecraft.world.entity.Entity;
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
import net.minecraft.world.level.Level;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.Blocks;
import net.neoforged.bus.api.SubscribeEvent;
import net.neoforged.neoforge.event.entity.EntityJoinLevelEvent;
import net.neoforged.neoforge.event.entity.EntityTravelToDimensionEvent;
import net.neoforged.neoforge.event.entity.living.LivingIncomingDamageEvent;
import net.neoforged.neoforge.event.entity.player.BonemealEvent;
import net.neoforged.neoforge.event.level.BlockEvent;
import net.neoforged.neoforge.event.level.BlockGrowFeatureEvent;
import net.neoforged.neoforge.event.level.block.CropGrowEvent;

public final class VoxelFlowWorldRules {

    @SubscribeEvent
    public static void onLivingIncomingDamage(LivingIncomingDamageEvent event) {
        /* Disable all vanilla combat/HP damage — everything routes through C11 DOD */
        event.setCanceled(true);
    }

    @SubscribeEvent
    public static void onEntityJoin(EntityJoinLevelEvent event) {
        if (event.getLevel().isClientSide()) return;
        Entity e = event.getEntity();
        if (e instanceof Player) return;

        if (e instanceof Enemy
                || e instanceof NeutralMob
                || e instanceof FlyingMob
                || e instanceof FlyingAnimal
                || e instanceof AmbientCreature
                || e instanceof Vex
                || e instanceof Allay
                || e instanceof Shulker
                || e instanceof EnderDragon
                || e instanceof WitherBoss
                || e instanceof AbstractVillager) {
            event.setCanceled(true);
        }
    }

    @SubscribeEvent
    public static void onPortalSpawn(BlockEvent.PortalSpawnEvent event) {
        event.setCanceled(true);
    }

    @SubscribeEvent
    public static void onDimensionTravel(EntityTravelToDimensionEvent event) {
        if (event.getDimension().equals(Level.NETHER) || event.getDimension().equals(Level.END)) {
            event.setCanceled(true);
        }
    }

    @SubscribeEvent
    public static void onCropGrow(CropGrowEvent.Pre event) {
        event.setResult(CropGrowEvent.Pre.Result.DO_NOT_GROW);
    }

    @SubscribeEvent
    public static void onFeatureGrow(BlockGrowFeatureEvent event) {
        event.setCanceled(true);
    }

    @SubscribeEvent
    public static void onBonemeal(BonemealEvent event) {
        event.setCanceled(true);
    }

    @SubscribeEvent
    public static void onNeighborNotify(BlockEvent.NeighborNotifyEvent event) {
        Block b = event.getState().getBlock();
        if (b == Blocks.REDSTONE_WIRE
                || b == Blocks.REDSTONE_TORCH
                || b == Blocks.REDSTONE_WALL_TORCH
                || b == Blocks.REPEATER
                || b == Blocks.COMPARATOR
                || b == Blocks.REDSTONE_BLOCK
                || b == Blocks.LEVER
                || b == Blocks.OBSERVER
                || b == Blocks.PISTON
                || b == Blocks.STICKY_PISTON) {
            event.setCanceled(true);
        }
    }
}
