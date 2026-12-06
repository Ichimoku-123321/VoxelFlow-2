package com.voxelflow.neoforge.mixin;

import com.voxelflow.neoforge.client.VoxelFlowAtlasCache;
import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlas;
import net.minecraft.resources.ResourceLocation;
import org.spongepowered.asm.mixin.Final;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(TextureAtlas.class)
public final class TextureAtlasMixin {
    @Shadow @Final private ResourceLocation location;

    @Inject(method = "upload", at = @At("TAIL"))
    private void voxelflow$compressBlockAtlasBC1(SpriteLoader.Preparations prep, CallbackInfo ci) {
        if (this.location.equals(TextureAtlas.LOCATION_BLOCKS)) {
            VoxelFlowAtlasCache.onBlockAtlasUpload(prep);
        }
    }
}
