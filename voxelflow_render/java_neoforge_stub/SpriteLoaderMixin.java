package com.voxelflow.mixin.client;

import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.server.packs.resources.ResourceManager;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyVariable;

import java.util.concurrent.CompletableFuture;
import java.util.concurrent.Executor;

/**
 * Exact Mixin hook verified against NeoForge 1.21.1 SpriteLoader.java (L123/L127).
 * Clamps mipLevel <= 1 to eliminate mipmap VRAM bloat and texture bleeding.
 */
@Mixin(SpriteLoader.class)
public abstract class SpriteLoaderMixin {
    @ModifyVariable(
        method = "loadAndStitch(Lnet/minecraft/server/packs/resources/ResourceManager;Lnet/minecraft/resources/ResourceLocation;ILjava/util/concurrent/Executor;)Ljava/util/concurrent/CompletableFuture;",
        at = @At("HEAD"),
        argsOnly = true,
        ordinal = 0
    )
    private int voxelflow$clampMipLevels(int mipLevel) {
        return Math.min(mipLevel, 1);
    }
}
