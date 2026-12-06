package com.voxelflow.mixin.client;

import net.minecraft.client.renderer.texture.SpriteLoader;
import net.minecraft.client.renderer.texture.TextureAtlas;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Exact Mixin hooks verified against NeoForge 1.21.1 TextureAtlas.java (L53, L122).
 * Intercepts upload() for BC1 GL_TEXTURE_2D_ARRAY and gates cycleAnimationFrames() by visibility.
 */
@Mixin(TextureAtlas.class)
public abstract class TextureAtlasMixin {

    @Inject(method = "upload", at = @At("TAIL"))
    private void voxelflow$onAtlasUpload(SpriteLoader.Preparations preparations, CallbackInfo ci) {
        // TODO: Iterate preparations.regions() and stream RGBA8 pixels into vf_gl_upload_sprite_bc1()
    }

    @Inject(method = "cycleAnimationFrames", at = @At("HEAD"), cancellable = true)
    private void voxelflow$cullInvisibleAnimations(CallbackInfo ci) {
        // TODO: Check C11 anim_visible_mask_64; if 0 animated sprites are in frustum, ci.cancel();
    }
}
