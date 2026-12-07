#pragma once

#include <memory>
#include <string>
#include <vector>

namespace Aion
{
    class Texture;
}

namespace BlockJumper
{
    /**
     * @brief RHI-agnostic 2D UI batch renderer for Block Jumper built on Aion::Renderer2D.
     *
     * Submits screen-space 2D UI quads into Aion's post-tone-mapping 2D overlay pass
     * across Vulkan, OpenGL, and WebGL 2 without backend-specific shaders or scene meshes.
     */
    class UICanvas2D
    {
    public:
        UICanvas2D() = default;
        ~UICanvas2D();

        void Initialize();
        void Shutdown();
        bool IsInitialized() const { return m_initialized; }

        void BeginRenderState(int screenWidth, int screenHeight);
        void FlushBatch(const std::shared_ptr<Aion::Texture>& texture, const std::vector<float>& vertexBuffer);
        void EndRenderState();

        static std::shared_ptr<Aion::Texture> LoadTexture(const std::string& resolvedPath);
        static std::shared_ptr<Aion::Texture> LoadSVGTexture(
            const std::string& resolvedPath, int targetWidth = 0, int targetHeight = 0);

    private:
        bool m_initialized = false;
        int m_activeScreenWidth = 1280;
        int m_activeScreenHeight = 720;
        std::shared_ptr<Aion::Texture> m_samplerGuardTex;
    };
} // namespace BlockJumper
