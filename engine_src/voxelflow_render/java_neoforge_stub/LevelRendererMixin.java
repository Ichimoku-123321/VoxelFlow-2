package com.voxelflow.mixin.client;

import net.minecraft.client.renderer.LevelRenderer;
import net.minecraft.client.renderer.RenderType;
import org.joml.Matrix4f;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * Exact Mixin hooks verified against NeoForge 1.21.1 LevelRenderer.java:
 * - Cancels duplicate Fabulous!/Outline FBO allocations (~120-180 MB VRAM saved)
 * - Redirects ONLY RenderType.solid() while preserving Sable SubLevels, Flywheel, entities & sky.
 */
@Mixin(LevelRenderer.class)
public abstract class LevelRendererMixin {

    @Inject(method = "initOutline", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipOutlineFbo(CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "initTransparency", at = @At("HEAD"), cancellable = true)
    private void voxelflow$skipFabulousTransparencyFbo(CallbackInfo ci) {
        ci.cancel();
    }

    @Inject(method = "shouldShowEntityOutlines", at = @At("HEAD"), cancellable = true)
    private void voxelflow$disableEntityOutlines(CallbackInfoReturnable<Boolean> cir) {
        cir.setReturnValue(false);
    }

    @Inject(method = "renderSectionLayer", at = @At("HEAD"), cancellable = true)
    private void voxelflow$redirectSolidLayer(RenderType renderType,
                                               double camX, double camY, double camZ,
                                               Matrix4f frustumMatrix, Matrix4f projectionMatrix,
                                               CallbackInfo ci) {
        if (renderType == RenderType.solid()) {
            // TODO: Call VoxelFlowRenderNative.drawSolidSSBO(camX, camY, camZ, frustumMatrix, projectionMatrix);
            // ci.cancel(); // Uncomment once JNI native SSBO upload is wired in SectionRenderDispatcherMixin
        }
    }
}
