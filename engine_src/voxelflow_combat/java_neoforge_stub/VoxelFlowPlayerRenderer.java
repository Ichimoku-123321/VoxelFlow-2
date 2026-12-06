package com.voxelflow.neoforge.client;

import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.vertex.BufferBuilder;
import com.mojang.blaze3d.vertex.BufferUploader;
import com.mojang.blaze3d.vertex.DefaultVertexFormat;
import com.mojang.blaze3d.vertex.PoseStack;
import com.mojang.blaze3d.vertex.Tesselator;
import com.mojang.blaze3d.vertex.VertexFormat;
import com.mojang.math.Axis;
import com.voxelflow.nativebridge.VoxelFlowNative;
import net.minecraft.client.Minecraft;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.renderer.GameRenderer;
import net.minecraft.client.renderer.LightTexture;
import net.minecraft.client.renderer.MultiBufferSource;
import net.minecraft.client.renderer.texture.OverlayTexture;
import net.minecraft.world.item.ItemDisplayContext;
import net.minecraft.world.item.ItemStack;
import net.minecraft.util.Mth;
import net.minecraft.world.entity.LivingEntity;
import net.minecraft.world.entity.player.Player;
import org.joml.Matrix4f;
import org.joml.Quaternionf;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public final class VoxelFlowPlayerRenderer {
    private static final ByteBuffer POSE_BUF = ByteBuffer.allocateDirect(6 * 10 * 4).order(ByteOrder.LITTLE_ENDIAN);

    /* Half-extents in blocks for the 6 humanoid cuboids: Torso, Head, ArmR, ArmL, LegR, LegL */
    private static final float[] HX = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
    private static final float[] HY = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
    private static final float[] HZ = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

    /* Distinct readable armor/limb colors for player & mobs while calibrating the pose engine */
    private static final int[] PLAYER_COLORS = {
            0xFF3E4A61, /* Torso */
            0xFFD9B296, /* Head */
            0xFF4D6282, /* ArmR */
            0xFF4D6282, /* ArmL */
            0xFF2B3242, /* LegR */
            0xFF2B3242  /* LegL */
    };

    private static final int[] MOB_COLORS = {
            0xFF4A5D44, /* Torso */
            0xFF6B8560, /* Head */
            0xFF566E4E, /* ArmR */
            0xFF566E4E, /* ArmL */
            0xFF344032, /* LegR */
            0xFF344032  /* LegL */
    };

    private VoxelFlowPlayerRenderer() {}

    public static void renderLiving(LivingEntity entity, float partialTick, PoseStack ps,
                                    MultiBufferSource buffers, int packedLight, boolean includeHead)
    {
        VoxelFlowNative.evalPlayerPose(POSE_BUF);

        float bodyYaw = Mth.lerp(partialTick, entity.yBodyRotO, entity.yBodyRot);
        int blk = LightTexture.block(packedLight);
        int sky = LightTexture.sky(packedLight);
        float lightMul = 0.28f + 0.72f * (Math.max(blk, sky) / 15.0f);

        int[] palette = (entity instanceof Player) ? PLAYER_COLORS : MOB_COLORS;

        ps.pushPose();
        ps.mulPose(Axis.YP.rotationDegrees(-bodyYaw));

        RenderSystem.enableDepthTest();
        RenderSystem.setShader(GameRenderer::getPositionColorShader);
        RenderSystem.setShaderColor(lightMul, lightMul, lightMul, 1.0f);

        for (int b = 0; b < 6; b++) {
            if (!includeHead && b == 1) continue;

            int off = b * 40;
            float px = POSE_BUF.getFloat(off);
            float py = POSE_BUF.getFloat(off + 4);
            float pz = POSE_BUF.getFloat(off + 8);
            float qx = POSE_BUF.getFloat(off + 12);
            float qy = POSE_BUF.getFloat(off + 16);
            float qz = POSE_BUF.getFloat(off + 20);
            float qw = POSE_BUF.getFloat(off + 24);
            float sx = POSE_BUF.getFloat(off + 28);
            float sy = POSE_BUF.getFloat(off + 32);
            float sz = POSE_BUF.getFloat(off + 36);

            ps.pushPose();
            ps.translate(px, py, pz);
            ps.mulPose(new Quaternionf(qx, qy, qz, qw));

            ps.pushPose();
            ps.scale(sx, sy, sz);
            drawShadedBox(ps.last().pose(), HX[b], HY[b], HZ[b], palette[b]);
            ps.popPose();

            /* Attach vanilla / custom held items cleanly to the hand end of ARM_R (2) and ARM_L (3) */
            if (b == 2 || b == 3) {
                ItemStack held = (b == 2) ? entity.getMainHandItem() : entity.getOffhandItem();
                if (!held.isEmpty()) {
                    ps.pushPose();
                    ps.translate(0.0f, -(HY[b] * sy) + 0.06f, 0.06f);
                    ps.mulPose(Axis.XP.rotationDegrees(90.0f));
                    ItemDisplayContext dctx = (b == 2)
                            ? ItemDisplayContext.THIRD_PERSON_RIGHT_HAND
                            : ItemDisplayContext.THIRD_PERSON_LEFT_HAND;
                    Minecraft.getInstance().getItemRenderer().renderStatic(
                            entity, held, dctx, b == 3, ps, buffers,
                            entity.level(), packedLight, OverlayTexture.NO_OVERLAY, entity.getId()
                    );
                    ps.popPose();
                }
            }
            ps.popPose();
        }

        RenderSystem.setShaderColor(1.0f, 1.0f, 1.0f, 1.0f);
        ps.popPose();
    }

    public static void drawShadedBox(Matrix4f mat, float hx, float hy, float hz, int argb) {
        int r0 = (argb >> 16) & 0xFF;
        int g0 = (argb >> 8) & 0xFF;
        int b0 = argb & 0xFF;

        BufferBuilder bb = Tesselator.getInstance().begin(VertexFormat.Mode.QUADS, DefaultVertexFormat.POSITION_COLOR);
        /* +Y top */
        emitQuad(bb, mat, -hx, hy, hz,  hx, hy, hz,  hx, hy,-hz, -hx, hy,-hz, r0, g0, b0, 255);
        /* -Y bottom */
        emitQuad(bb, mat, -hx,-hy,-hz,  hx,-hy,-hz,  hx,-hy, hz, -hx,-hy, hz, (r0*180)>>8, (g0*180)>>8, (b0*180)>>8, 255);
        /* +Z front */
        emitQuad(bb, mat, -hx,-hy, hz,  hx,-hy, hz,  hx, hy, hz, -hx, hy, hz, (r0*235)>>8, (g0*235)>>8, (b0*235)>>8, 255);
        /* -Z back */
        emitQuad(bb, mat,  hx,-hy,-hz, -hx,-hy,-hz, -hx, hy,-hz,  hx, hy,-hz, (r0*215)>>8, (g0*215)>>8, (b0*215)>>8, 255);
        /* +X left */
        emitQuad(bb, mat,  hx,-hy, hz,  hx,-hy,-hz,  hx, hy,-hz,  hx, hy, hz, (r0*205)>>8, (g0*205)>>8, (b0*205)>>8, 255);
        /* -X right */
        emitQuad(bb, mat, -hx,-hy,-hz, -hx,-hy, hz, -hx, hy, hz, -hx, hy,-hz, (r0*205)>>8, (g0*205)>>8, (b0*205)>>8, 255);
        BufferUploader.drawWithShader(bb.buildOrThrow());
    }

    private static void emitQuad(BufferBuilder bb, Matrix4f mat,
                                 float x0, float y0, float z0,
                                 float x1, float y1, float z1,
                                 float x2, float y2, float z2,
                                 float x3, float y3, float z3,
                                 int r, int g, int b, int a)
    {
        bb.addVertex(mat, x0, y0, z0).setColor(r, g, b, a);
        bb.addVertex(mat, x1, y1, z1).setColor(r, g, b, a);
        bb.addVertex(mat, x2, y2, z2).setColor(r, g, b, a);
        bb.addVertex(mat, x3, y3, z3).setColor(r, g, b, a);
    }
}
