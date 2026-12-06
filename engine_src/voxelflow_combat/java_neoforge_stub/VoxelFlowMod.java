package com.voxelflow.neoforge;

import com.voxelflow.neoforge.client.VoxelFlowClientEvents;
import net.neoforged.api.distmarker.Dist;
import net.neoforged.bus.api.IEventBus;
import net.neoforged.fml.common.Mod;
import net.neoforged.fml.loading.FMLEnvironment;
import net.neoforged.neoforge.common.NeoForge;

@Mod(VoxelFlowMod.MOD_ID)
public final class VoxelFlowMod {
    public static final String MOD_ID = "voxelflow";

    public VoxelFlowMod(IEventBus modEventBus) {
        NeoForge.EVENT_BUS.register(VoxelFlowTickHook.class);
        NeoForge.EVENT_BUS.register(VoxelFlowWorldRules.class);

        if (FMLEnvironment.dist == Dist.CLIENT) {
            modEventBus.addListener(VoxelFlowClientEvents::onRegisterKeys);
            NeoForge.EVENT_BUS.register(VoxelFlowClientEvents.class);
        }
    }
}
