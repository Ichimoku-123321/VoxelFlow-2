package com.voxelflow.fabric.mixin;

import com.mojang.blaze3d.platform.Window;
import com.voxelflow.fabric.client.VoxelFlowLoop;
import net.minecraft.client.Minecraft;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

import java.io.File;

@Mixin(Minecraft.class)
public abstract class MinecraftMixin {
    @Shadow @Final private Window window;
    @Shadow @Final public File gameDirectory;
    @Shadow public abstract void stop();

    @Inject(method = "pauseGame", at = @At("HEAD"), cancellable = true)
    private void voxelflow$cancelPauseGame(boolean pauseOnly, CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "runTick", at = @At("HEAD"), cancellable = true)
    private void voxelflow$overrideAllMinecraft(boolean renderLevel, CallbackInfo ci) {
        VoxelFlowLoop.onRunTick((Minecraft) (Object) this, this.window, this.gameDirectory, this::stop, ci);
    }
}
