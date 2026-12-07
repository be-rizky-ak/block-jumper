#include "UICanvas2D.h"

#include <algorithm>

#include "Aion/Math/Vector2.h"
#include "Aion/Math/Vector4.h"
#include "Aion/Renderer/Renderer2D.h"
#include "Aion/Renderer/Texture.h"
#include "Aion/Renderer/TextureFormat.h"
#include "Aion/Renderer/TextureLibrary.h"

namespace BlockJumper
{
    UICanvas2D::~UICanvas2D()
    {
        Shutdown();
    }

    std::shared_ptr<Aion::Texture> UICanvas2D::LoadTexture(const std::string& resolvedPath)
    {
        return Aion::TextureLibrary::Load(resolvedPath);
    }

    std::shared_ptr<Aion::Texture> UICanvas2D::LoadSVGTexture(
        const std::string& resolvedPath, int targetWidth, int targetHeight)
    {
        return Aion::TextureLibrary::LoadSVG(resolvedPath, targetWidth, targetHeight);
    }

    void UICanvas2D::Initialize()
    {
        if (m_initialized)
        {
            return;
        }

        // 1x1 non-mipmapped (MipLevels=1, Linear, ClampToEdge) texture used to ensure
        // Renderer2D::Flush's final batch leaves a non-mipmapped GL_SAMPLER bound on
        // texture unit 0 on OpenGL / WebGL 2, preserving cubemap completeness for the
        // 1-mip EnvironmentMap skybox pass on subsequent frames.
        Aion::TextureSpecification guardSpec;
        guardSpec.Width = 1;
        guardSpec.Height = 1;
        guardSpec.Format = Aion::TextureFormat::RGBA8;
        guardSpec.MinFilter = Aion::TextureFilter::Linear;
        guardSpec.MagFilter = Aion::TextureFilter::Linear;
        guardSpec.WrapS = Aion::TextureWrap::ClampToEdge;
        guardSpec.WrapT = Aion::TextureWrap::ClampToEdge;
        guardSpec.WrapR = Aion::TextureWrap::ClampToEdge;
        guardSpec.GenerateMipmaps = false;
        guardSpec.Type = Aion::TextureType::Texture2D;
        guardSpec.MipLevels = 1;

        const uint32_t transparentPixel = 0x00000000u;
        m_samplerGuardTex = std::make_shared<Aion::Texture>(guardSpec, &transparentPixel);

        m_initialized = true;
    }

    void UICanvas2D::Shutdown()
    {
        m_samplerGuardTex.reset();
        m_initialized = false;
    }

    void UICanvas2D::BeginRenderState(int screenWidth, int screenHeight)
    {
        m_activeScreenWidth = std::max(1, screenWidth);
        m_activeScreenHeight = std::max(1, screenHeight);
        Aion::Renderer2D::SetCustomProjection(
            Aion::Renderer2D::BuildScreenSpaceProjection(
                static_cast<uint32_t>(m_activeScreenWidth),
                static_cast<uint32_t>(m_activeScreenHeight)));
    }

    void UICanvas2D::FlushBatch(
        const std::shared_ptr<Aion::Texture>& texture,
        const std::vector<float>& vertexBuffer)
    {
        if (vertexBuffer.size() < 48 || m_activeScreenWidth <= 0 || m_activeScreenHeight <= 0)
        {
            return;
        }

        const float screenW = static_cast<float>(m_activeScreenWidth);
        const float screenH = static_cast<float>(m_activeScreenHeight);

        // Each UI quad consists of 2 triangles (6 vertices * 8 floats = 48 floats):
        // [x_ndc, y_ndc, u, v, r, g, b, a] where NDC x is [-1..1] left-to-right
        // and NDC y is [-1..1] bottom-to-top.
        const size_t quadCount = vertexBuffer.size() / 48u;
        for (size_t q = 0; q < quadCount; ++q)
        {
            const float* base = vertexBuffer.data() + q * 48u;

            float xLeft = base[0];
            float xRight = base[0];
            float yBottomNdc = base[1];
            float yTopNdc = base[1];
            float uLeft = base[2];
            float uRight = base[2];
            float vBottom = base[3];
            float vTop = base[3];

            for (size_t v = 1; v < 6; ++v)
            {
                const float vx = base[v * 8u + 0u];
                const float vy = base[v * 8u + 1u];
                const float vu = base[v * 8u + 2u];
                const float vv = base[v * 8u + 3u];

                if (vx < xLeft)
                {
                    xLeft = vx;
                    uLeft = vu;
                }
                if (vx > xRight)
                {
                    xRight = vx;
                    uRight = vu;
                }
                if (vy < yBottomNdc)
                {
                    yBottomNdc = vy;
                    vBottom = vv;
                }
                if (vy > yTopNdc)
                {
                    yTopNdc = vy;
                    vTop = vv;
                }
            }

            const float px0 = (xLeft * 0.5f + 0.5f) * screenW;
            const float px1 = (xRight * 0.5f + 0.5f) * screenW;
            const float pyTop = (0.5f - yTopNdc * 0.5f) * screenH;
            const float pyBottom = (0.5f - yBottomNdc * 0.5f) * screenH;

            const float quadW = px1 - px0;
            const float quadH = pyBottom - pyTop;
            if (quadW <= 0.0f || quadH <= 0.0f)
            {
                continue;
            }

            const Aion::Vector4 color(base[4], base[5], base[6], base[7]);
            if (texture)
            {
                Aion::Renderer2D::DrawQuad(
                    Aion::Vector2(px0, pyTop),
                    Aion::Vector2(quadW, quadH),
                    texture,
                    color,
                    Aion::Vector4(uLeft, vTop, uRight, vBottom));
            }
            else
            {
                Aion::Renderer2D::DrawQuad(
                    Aion::Vector2(px0, pyTop),
                    Aion::Vector2(quadW, quadH),
                    color);
            }
        }
    }

    void UICanvas2D::EndRenderState()
    {
        if (m_samplerGuardTex)
        {
            Aion::Renderer2D::DrawQuad(
                Aion::Vector2(0.0f, 0.0f),
                Aion::Vector2(1.0f, 1.0f),
                m_samplerGuardTex,
                Aion::Vector4(0.0f, 0.0f, 0.0f, 0.0f),
                Aion::Vector4(0.0f, 0.0f, 1.0f, 1.0f),
                10000);
        }
        Aion::Renderer2D::UseScreenSpaceProjection();
    }
} // namespace BlockJumper
