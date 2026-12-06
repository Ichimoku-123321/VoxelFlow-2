package com.voxelflow.fabric.mixin;

import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.DeltaTracker;
import net.minecraft.client.gui.Gui;
import net.minecraft.client.gui.GuiGraphics;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Gui.class)
public final class GuiMixin {
    @Inject(method = "renderPlayerHealth", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipVanillaHealth(GuiGraphics gg, CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "renderItemHotbar", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipHotbarInCombat(GuiGraphics gg, DeltaTracker deltaTracker, CallbackInfo ci) {
        if (VoxelFlowNative.invIsCombatMode()) {
            ci.cancel();
        }
    }
}
