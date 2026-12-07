#include "VisualEffectsSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Aion/Assets/MeshFactory.h"
#include "Aion/Math/Quaternion.h"
#include "Aion/Renderer/Material.h"
#include "Aion/Scene/InstancedMesh.h"
#include "Aion/Scene/Scene.h"

namespace BlockJumper
{
    VisualEffectsSystem::VisualEffectsSystem() = default;

    VisualEffectsSystem::~VisualEffectsSystem()
    {
        Shutdown();
    }

    void VisualEffectsSystem::Initialize()
    {
        if (m_initialized)
        {
            return;
        }

        m_particleMesh = std::shared_ptr<Aion::Mesh>(Aion::MeshFactory::CreateCube());
        m_particleMaterial = std::make_shared<Aion::Material>();
        m_particleMaterial->BaseColor = Aion::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
        m_particleMaterial->MetallicFactor = 0.0f;
        m_particleMaterial->RoughnessFactor = 0.85f;
        m_particleMaterial->EmissiveFactor = Aion::Vector3(0.0f, 0.0f, 0.0f);
        m_particleMaterial->SetTransparent(true);

        m_instanceScratch.reserve(MAX_PARTICLES);
        m_initialized = true;

        if (m_scene)
        {
            AttachToScene(m_scene);
        }
    }

    void VisualEffectsSystem::AttachToScene(Aion::Scene* scene)
    {
        if (!scene)
        {
            return;
        }

        EnsureInitialized();

        if (m_scene == scene && m_instancedMesh)
        {
            return;
        }

        if (m_scene && m_instancedMesh)
        {
            m_scene->RemoveRoot(m_instancedMesh);
            m_instancedMesh.reset();
        }

        m_scene = scene;
        m_instancedMesh = m_scene->CreateInstancedMesh(
            m_particleMesh, m_particleMaterial, MAX_PARTICLES);
        if (m_instancedMesh)
        {
            m_instancedMesh->SetName("VFXParticlesInstancedMesh");
            m_instancedMesh->SetCastShadows(false);
            m_instancedMesh->SetReceiveShadows(false);
            m_instancedMesh->SetGPUCullingEnabled(false);
            m_instancedMesh->SetRenderMode(Aion::InstancingRenderMode::CPUDirect);
        }

        SyncInstances();
    }

    void VisualEffectsSystem::Shutdown()
    {
        if (m_scene && m_instancedMesh)
        {
            m_scene->RemoveRoot(m_instancedMesh);
        }
        m_instancedMesh.reset();
        m_scene = nullptr;

        if (!m_initialized)
        {
            return;
        }

        m_particleMaterial.reset();
        m_particleMesh.reset();
        m_instanceScratch.clear();
        m_initialized = false;
    }

    void VisualEffectsSystem::EnsureInitialized()
    {
        if (!m_initialized)
        {
            Initialize();
        }
    }

    void VisualEffectsSystem::SyncInstances()
    {
        if (!m_instancedMesh)
        {
            return;
        }

        m_instanceScratch.clear();

        for (const auto& p : m_particles)
        {
            if (!p.Active)
            {
                continue;
            }

            const float lifeRatio = std::clamp(p.Lifetime / std::max(0.001f, p.MaxLifetime), 0.0f, 1.0f);
            const float alpha = p.Color.w * lifeRatio;
            if (alpha <= 0.001f)
            {
                continue;
            }

            const float currentSize = p.Size * (0.5f + 0.5f * lifeRatio);

            Aion::InstanceData inst;
            inst.position = p.Position;
            inst.rotation = Aion::Quaternion::Identity();
            inst.scale = Aion::Vector3(currentSize, currentSize, currentSize);
            inst.color = Aion::Vector4(p.Color.x, p.Color.y, p.Color.z, alpha);
            m_instanceScratch.push_back(inst);
        }

        if (m_instanceScratch.empty())
        {
            m_instancedMesh->ClearInstances();
            m_instancedMesh->SetVisible(false);
        }
        else
        {
            m_instancedMesh->SetInstances(m_instanceScratch);
            m_instancedMesh->SetVisible(true);
        }
    }

    void VisualEffectsSystem::Reset()
    {
        for (auto& p : m_particles)
        {
            p.Active = false;
        }
        m_fallStreakTimer = 0.0f;
        SyncInstances();
    }

    size_t VisualEffectsSystem::GetActiveParticleCount() const
    {
        size_t count = 0;
        for (const auto& p : m_particles)
        {
            if (p.Active)
            {
                count++;
            }
        }
        return count;
    }

    void VisualEffectsSystem::TriggerJumpDust(const Aion::Vector3& feetPosition)
    {
        int spawned = 0;
        const int TARGET_SPAWN = 8;

        for (auto& p : m_particles)
        {
            if (!p.Active)
            {
                float angle = (static_cast<float>(spawned) / static_cast<float>(TARGET_SPAWN)) * 6.283185f;
                float jitter = static_cast<float>(std::rand() % 100) / 100.0f * 0.4f;
                float speed = 1.2f + jitter;

                p.Position = feetPosition + Aion::Vector3(std::cos(angle) * 0.15f, 0.05f, std::sin(angle) * 0.15f);
                p.Velocity = Aion::Vector3(std::cos(angle) * speed, 0.75f + jitter * 0.5f, std::sin(angle) * speed);
                p.Color = Aion::Vector4(0.92f, 0.90f, 0.82f, 0.70f);
                p.Size = 0.10f + (static_cast<float>(std::rand() % 100) / 100.0f) * 0.04f;
                p.Lifetime = 0.22f;
                p.MaxLifetime = 0.22f;
                p.Active = true;

                spawned++;
                if (spawned >= TARGET_SPAWN)
                {
                    break;
                }
            }
        }

        if (spawned > 0)
        {
            SyncInstances();
        }
    }

    void VisualEffectsSystem::TriggerDoubleJumpBurst(const Aion::Vector3& feetPosition)
    {
        int spawned = 0;
        const int TARGET_SPAWN = 10;

        for (auto& p : m_particles)
        {
            if (!p.Active)
            {
                float angle = (static_cast<float>(spawned) / static_cast<float>(TARGET_SPAWN)) * 6.283185f;
                float speed = 1.8f + (static_cast<float>(std::rand() % 100) / 100.0f) * 0.5f;

                p.Position = feetPosition + Aion::Vector3(std::cos(angle) * 0.12f, -0.05f, std::sin(angle) * 0.12f);
                p.Velocity = Aion::Vector3(std::cos(angle) * speed, -0.8f, std::sin(angle) * speed);
                p.Color = Aion::Vector4(0.40f, 0.85f, 1.0f, 0.85f);
                p.Size = 0.12f + (static_cast<float>(std::rand() % 100) / 100.0f) * 0.05f;
                p.Lifetime = 0.25f;
                p.MaxLifetime = 0.25f;
                p.Active = true;

                spawned++;
                if (spawned >= TARGET_SPAWN)
                {
                    break;
                }
            }
        }

        if (spawned > 0)
        {
            SyncInstances();
        }
    }

    void VisualEffectsSystem::TriggerLandingBurst(const Aion::Vector3& feetPosition, float landingVelocity)
    {
        int spawned = 0;
        const int TARGET_SPAWN = 12;
        float speedScale = std::min(2.0f, std::max(0.8f, std::abs(landingVelocity) * 0.25f));

        for (auto& p : m_particles)
        {
            if (!p.Active)
            {
                float angle = (static_cast<float>(spawned) / static_cast<float>(TARGET_SPAWN)) * 6.283185f;
                float jitter = static_cast<float>(std::rand() % 100) / 100.0f * 0.5f;
                float speed = (2.0f + jitter) * speedScale;

                p.Position = feetPosition + Aion::Vector3(std::cos(angle) * 0.20f, 0.04f, std::sin(angle) * 0.20f);
                p.Velocity = Aion::Vector3(std::cos(angle) * speed, 0.35f, std::sin(angle) * speed);
                p.Color = Aion::Vector4(0.85f, 0.88f, 0.84f, 0.80f);
                p.Size = 0.12f + (static_cast<float>(std::rand() % 100) / 100.0f) * 0.05f;
                p.Lifetime = 0.28f;
                p.MaxLifetime = 0.28f;
                p.Active = true;

                spawned++;
                if (spawned >= TARGET_SPAWN)
                {
                    break;
                }
            }
        }

        if (spawned > 0)
        {
            SyncInstances();
        }
    }

    void VisualEffectsSystem::TriggerFallingStreak(const Aion::Vector3& playerPosition)
    {
        m_fallStreakTimer += 0.016f;
        if (m_fallStreakTimer < 0.04f)
        {
            return;
        }
        m_fallStreakTimer = 0.0f;

        int spawned = 0;
        for (auto& p : m_particles)
        {
            if (!p.Active)
            {
                float rx = (static_cast<float>(std::rand() % 100) / 50.0f - 1.0f) * 0.35f;
                float rz = (static_cast<float>(std::rand() % 100) / 50.0f - 1.0f) * 0.35f;

                p.Position = playerPosition + Aion::Vector3(rx, 0.5f, rz);
                p.Velocity = Aion::Vector3(rx * 0.5f, 2.8f, rz * 0.5f);
                p.Color = Aion::Vector4(0.70f, 0.82f, 0.95f, 0.55f);
                p.Size = 0.08f;
                p.Lifetime = 0.20f;
                p.MaxLifetime = 0.20f;
                p.Active = true;

                spawned++;
                if (spawned >= 2)
                {
                    break;
                }
            }
        }

        if (spawned > 0)
        {
            SyncInstances();
        }
    }

    void VisualEffectsSystem::Update(float deltaTime)
    {
        if (deltaTime <= 0.0f)
        {
            return;
        }
        if (deltaTime > 0.05f)
        {
            deltaTime = 0.05f;
        }

        bool hadActive = false;
        for (auto& p : m_particles)
        {
            if (!p.Active)
            {
                continue;
            }

            hadActive = true;
            p.Lifetime -= deltaTime;
            if (p.Lifetime <= 0.0f)
            {
                p.Active = false;
                continue;
            }

            p.Position = p.Position + p.Velocity * deltaTime;
            p.Velocity.x *= 0.88f;
            p.Velocity.z *= 0.88f;
            p.Velocity.y -= 1.8f * deltaTime;
        }

        if (hadActive)
        {
            SyncInstances();
        }
    }

    void VisualEffectsSystem::Render(const Aion::Matrix4& viewProjection)
    {
        (void)viewProjection;
    }
} // namespace BlockJumper
