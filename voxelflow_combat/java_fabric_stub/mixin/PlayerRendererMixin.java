package com.voxelflow.fabric.mixin;

import com.mojang.blaze3d.vertex.PoseStack;
import com.voxelflow.fabric.client.VoxelFlowClientMod;
import com.voxelflow.fabric.client.VoxelFlowPlayerRenderer;
import net.minecraft.client.Minecraft;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.entity.player.PlayerRenderer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(PlayerRenderer.class)
public final class PlayerRendererMixin {
    @Inject(method = "render(Lnet/minecraft/client/player/AbstractClientPlayer;FFLcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/MultiBufferSource;I)V",
            at = @At("HEAD"), cancellable = true)
    private void voxelflow$renderPlayer6Bone(AbstractClientPlayer entity, float entityYaw, float partialTicks,
                                             PoseStack poseStack, MultiBufferSource buffer, int packedLight,
                                             CallbackInfo ci) {
        Minecraft mc = Minecraft.getInstance();
        if (entity == mc.player && !mc.options.getCameraType().isFirstPerson()) {
            long nowNs = System.nanoTime();
            float dt = VoxelFlowClientMod.consumeAnimDt(nowNs);
            VoxelFlowClientMod.stepPlayerAnim(mc, dt, nowNs);
        }
        VoxelFlowPlayerRenderer.renderLiving(entity, partialTicks, poseStack, buffer, packedLight, true);
        ci.cancel();
    }
}
