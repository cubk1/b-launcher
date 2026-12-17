#include "ui/imgui/gfx/FrameDigest.h"

#include "imgui.h"

#include <cstdint>

namespace UiGfx {

    static_assert(sizeof(ImDrawVert) == 20, "ImDrawVert layout must be tightly packed without padding");
    static_assert(sizeof(ShaderUtil::Prim) == 76, "ShaderUtil::Prim layout must be tightly packed without padding");

    FrameSignature hashDrawData(const ImDrawData* drawData, int width, int height, float clearR, float clearG,
                                float clearB, float clearA, int cornerRadiusPx) {
        FrameSignature out{};
        if (drawData == nullptr || !drawData->Valid || width <= 0 || height <= 0) {
            out.forcePresent = true;
            return out;
        }
        if (drawData->Textures != nullptr) {
            for (const ImTextureData* tex : *drawData->Textures) {
                if (tex != nullptr && tex->Status != ImTextureStatus_OK &&
                    tex->Status != ImTextureStatus_Destroyed) {
                    out.forcePresent = true;
                    break;
                }
            }
        }

        DigestBuilder h;
        h.feedTag(0x4652414D45444947ull); // "FRAMEDIG"
        h.feedPod(width);
        h.feedPod(height);
        h.feedPod(clearR);
        h.feedPod(clearG);
        h.feedPod(clearB);
        h.feedPod(clearA);
        h.feedPod(cornerRadiusPx);
        h.feedPod(drawData->DisplayPos.x);
        h.feedPod(drawData->DisplayPos.y);
        h.feedPod(drawData->DisplaySize.x);
        h.feedPod(drawData->DisplaySize.y);
        h.feedPod(drawData->FramebufferScale.x);
        h.feedPod(drawData->FramebufferScale.y);
        h.feedPod(drawData->CmdListsCount);
        h.feedPod(drawData->TotalIdxCount);
        h.feedPod(drawData->TotalVtxCount);

        for (int listIdx = 0; listIdx < drawData->CmdListsCount; listIdx++) {
            const ImDrawList* list = drawData->CmdLists[listIdx];
            if (list == nullptr) {
                h.feedTag(0);
                continue;
            }
            h.feedTag(0x4C49535400000001ull);
            h.feedPod(list->CmdBuffer.Size);
            h.feedPod(list->IdxBuffer.Size);
            h.feedPod(list->VtxBuffer.Size);

            if (list->VtxBuffer.Size > 0) {
                h.feedBytes(list->VtxBuffer.Data, (size_t) list->VtxBuffer.Size * sizeof(ImDrawVert));
            }
            if (list->IdxBuffer.Size > 0) {
                h.feedBytes(list->IdxBuffer.Data, (size_t) list->IdxBuffer.Size * sizeof(ImDrawIdx));
            }

            for (int cmdIdx = 0; cmdIdx < list->CmdBuffer.Size; cmdIdx++) {
                const ImDrawCmd& cmd = list->CmdBuffer[cmdIdx];
                h.feedPod(cmd.ClipRect.x);
                h.feedPod(cmd.ClipRect.y);
                h.feedPod(cmd.ClipRect.z);
                h.feedPod(cmd.ClipRect.w);
                h.feedPod(cmd.ElemCount);
                h.feedPod(cmd.VtxOffset);
                h.feedPod(cmd.IdxOffset);
                const uint64_t texId = (uint64_t) cmd.GetTexID();
                h.feedPod(texId);
                const int texUniqueId = cmd.TexRef._TexData != nullptr ? cmd.TexRef._TexData->UniqueID : 0;
                h.feedPod(texUniqueId);

                const auto cbPtr = reinterpret_cast<uintptr_t>(cmd.UserCallback);
                h.feedPod(cbPtr);
                if (cmd.UserCallback != nullptr) {
                    if (cmd.UserCallback == ImDrawCallback_ResetRenderState) {
                        h.feedTag(0x5253545354415445ull); // "RSTSTATE"
                    } else if (ShaderUtil::isExecuteCallback(cbPtr)) {
                        const auto* payload = static_cast<const unsigned char*>(cmd.UserCallbackData);
                        const size_t payloadSize = cmd.UserCallbackDataSize > 0 ? (size_t) cmd.UserCallbackDataSize : 0;
                        if (!feedShaderUtilPayload(h, payload, payloadSize)) {
                            out.forcePresent = true;
                        }
                    } else if (cmd.UserCallbackDataSize > 0 && cmd.UserCallbackData != nullptr) {
                        h.feedPod(cmd.UserCallbackDataSize);
                        h.feedBytes(cmd.UserCallbackData, (size_t) cmd.UserCallbackDataSize);
                    } else if (cmd.UserCallbackData != nullptr) {
                        out.forcePresent = true;
                    }
                }
            }
        }

        out.digest = h.finish();
        return out;
    }

} // namespace UiGfx
