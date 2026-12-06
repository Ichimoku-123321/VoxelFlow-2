package com.voxelflow.neoforge.mixin;

import com.mojang.blaze3d.platform.NativeImage;
import net.minecraft.client.renderer.texture.MipmapGenerator;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyVariable;

@Mixin(MipmapGenerator.class)
public final class MipmapGeneratorMixin {
    @ModifyVariable(method = "generateMipLevels", at = @At("HEAD"), argsOnly = true, index = 1)
    private static int voxelflow$clampMipLevel(int mipLevel) {
        /* Clamp mipmaps to 0..1 to slash VRAM usage and atlas upload stalls on GTX 1060 3GB */
        return Math.min(mipLevel, 1);
    }
}
