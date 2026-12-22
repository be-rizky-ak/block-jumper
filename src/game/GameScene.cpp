#include "GameScene.h"
#include "ResourcePath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <mutex>
#include <utility>

#include "Aion/Assets/AssetManager.h"
#include "Aion/Assets/Image.h"
#include "Aion/Assets/Mesh.h"
#include "Aion/Assets/MeshFactory.h"
#include "Aion/Audio/AudioClip.h"
#include "Aion/Audio/AudioSystem.h"
#include "Aion/Core/TaskSystem.h"
#include "Aion/Importers/ModelImporter.h"
#include "Aion/Math/Math.h"
#include "Aion/Math/Quaternion.h"
#include "Aion/Renderer/Material.h"
#include "Aion/Renderer/PostProcessConfig.h"
#include "Aion/Renderer/VisibilityConfig.h"
#include "Aion/Scene/CameraComponent.h"
#include "Aion/Scene/MeshRenderer.h"
#include "Aion/Scene/PerspectiveCamera.h"

namespace BlockJumper
{
    namespace
    {
        Aion::Vector3 LerpVec3(const Aion::Vector3& a, const Aion::Vector3& b, float t)
        {
            return a + (b - a) * t;
        }
        const float* GetSRGBByteToLinearLUT()
        {
            static const auto kLut = []() {
                std::array<float, 256> table{};
                for (int i = 0; i < 256; ++i)
                {
                    const float s = static_cast<float>(i) / 255.0f;
                    table[static_cast<size_t>(i)] = (s <= 0.04045f)
                        ? (s / 12.92f)
                        : std::pow((s + 0.055f) / 1.055f, 2.4f);
                }
                return table;
            }();
            return kLut.data();
        }
    } // namespace
    std::shared_ptr<Aion::Image> GameScene::LoadLinearizedSkyboxImage(const std::string& filepath)
    {
        // Match EnvironmentMap::InitFromEquirectangular's stbi_set_flip_vertically_on_load(true)
        // so the sky dome is upright (clean lower hemisphere under the downward isometric camera).
        // Serialize Image::Load calls because Aion::Image::Load toggles stb_image's global
        // stbi_set_flip_vertically_on_load state, which otherwise races when Grassland and Snow
        // skyboxes decode concurrently on TaskSystem worker threads.
        std::shared_ptr<Aion::Image> srcImage;
        {
            static std::mutex s_imageLoadMutex;
            std::lock_guard<std::mutex> lock(s_imageLoadMutex);
            srcImage = Aion::Image::Load(filepath, false, true);
        }
        if (!srcImage || !srcImage->IsValid())
        {
            return nullptr;
        }
        if (srcImage->IsHDR())
        {
            return srcImage;
        }

        const int width = srcImage->GetWidth();
        const int height = srcImage->GetHeight();
        const int channels = srcImage->GetChannels();
        const uint8_t* srcBytes = srcImage->GetData8();
        if (!srcBytes || width <= 0 || height <= 0 || channels < 3)
        {
            return srcImage;
        }

        // AionSDK 2.0.1 EnvironmentMap::InitFromImage uploads 8-bit images as linear RGBA8/RGB8,
        // which causes double-gamma bleaching when tonemap.frag applies LinearToSRGB().
        // Convert 8-bit sRGB RGB channels to linear float so EnvironmentMap uploads true linear radiance.
        const float* lut = GetSRGBByteToLinearLUT();
        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        std::vector<float> linearData(pixelCount * static_cast<size_t>(channels));

        if (channels == 3)
        {
            for (size_t i = 0; i < pixelCount; ++i)
            {
                const size_t idx = i * 3;
                linearData[idx + 0] = lut[srcBytes[idx + 0]];
                linearData[idx + 1] = lut[srcBytes[idx + 1]];
                linearData[idx + 2] = lut[srcBytes[idx + 2]];
            }
        }
        else
        {
            for (size_t i = 0; i < pixelCount; ++i)
            {
                const size_t idx = i * static_cast<size_t>(channels);
                linearData[idx + 0] = lut[srcBytes[idx + 0]];
                linearData[idx + 1] = lut[srcBytes[idx + 1]];
                linearData[idx + 2] = lut[srcBytes[idx + 2]];
                for (int c = 3; c < channels; ++c)
                {
                    linearData[idx + static_cast<size_t>(c)] = static_cast<float>(srcBytes[idx + static_cast<size_t>(c)]) / 255.0f;
                }
            }
        }

        return std::make_shared<Aion::Image>(width, height, channels, linearData.data());
    }

    void GameScene::Setup(Aion::Scene* scene, const GameConfig& config, float aspectRatio, Aion::Renderer* renderer)
    {
        SetupWithPreloaded(scene, config, aspectRatio, renderer, nullptr, nullptr, nullptr, true);
    }

    void GameScene::SetupWithPreloaded(
        Aion::Scene* scene,
        const GameConfig& config,
        float aspectRatio,
        Aion::Renderer* renderer,
        std::shared_ptr<Aion::EnvironmentMap> grassEnvMap,
        std::shared_ptr<Aion::EnvironmentMap> snowEnvMap,
        std::shared_ptr<Aion::Model> charModel,
        bool spawnAsyncSnowFallback)
    {
        if (!scene)
        {
            return;
        }

        if (m_aliveToken)
        {
            *m_aliveToken = false;
        }
        m_aliveToken = std::make_shared<bool>(true);

        m_scene = scene;
        m_renderer = renderer;
        m_config = config;
        m_gameState = GameState::Playing;
        m_fallTimer = 0.0f;

        std::cout << "[GameScene] Initializing 2.5D Isometric Block Jumper scene..." << std::endl;

        ConfigureRendererPipeline();

        // Initialize persistent skybox environment maps
        if (m_renderer)
        {
            if (grassEnvMap)
            {
                m_grassEnvMap = grassEnvMap;
            }
            else
            {
                std::string grassSkyPath = ResolveAsset(m_config.Rendering.GrassSkyboxPath);
                auto grassImage = LoadLinearizedSkyboxImage(grassSkyPath);
                if (grassImage && grassImage->IsValid())
                {
                    m_grassEnvMap = Aion::EnvironmentMap::CreateFromImage(grassImage);
                }
                else
                {
                    m_grassEnvMap = Aion::EnvironmentMap::CreateFromEquirectangular(grassSkyPath);
                }
            }

            if (snowEnvMap)
            {
                m_snowEnvMap = snowEnvMap;
            }
            else if (spawnAsyncSnowFallback)
            {
                std::string snowSkyPath = ResolveAsset(m_config.Rendering.SnowSkyboxPath);
                auto aliveToken = m_aliveToken;
                // Asynchronously decode secondary skybox on TaskSystem worker thread
                Aion::TaskSystem::Run([this, aliveToken, snowSkyPath]() {
                    std::cout << "[GameScene] Decoding linearized Snow skybox (4096x2048) asynchronously on TaskSystem worker thread..." << std::endl;
                    auto snowImage = LoadLinearizedSkyboxImage(snowSkyPath);
                    Aion::TaskSystem::PostToMainThread([this, aliveToken, snowSkyPath, snowImage]() {
                        if (!aliveToken || !*aliveToken || !m_renderer)
                        {
                            return;
                        }
                        std::shared_ptr<Aion::EnvironmentMap> createdSnowMap;
                        if (snowImage && snowImage->IsValid())
                        {
                            createdSnowMap = Aion::EnvironmentMap::CreateFromImage(snowImage);
                            std::cout << "[GameScene] Snow skybox GPU cubemap initialized on main thread via TaskSystem handoff." << std::endl;
                        }
                        else
                        {
                            createdSnowMap = Aion::EnvironmentMap::CreateFromEquirectangular(snowSkyPath);
                        }
                        SetSnowSkybox(std::move(createdSnowMap));
                    });
                });
            }

            if (m_grassEnvMap && m_grassEnvMap->IsValid())
            {
                m_renderer->SetEnvironmentMap(m_grassEnvMap);
                m_renderer->SetShowSkybox(true);
                // Keep IBL disabled on AionSDK 2.0.1: standard.frag replaces u_AmbientColor with
                // unscaled 1.0x sky irradiance when u_UseIBL != 0, washing out 3-tone isometric contrast.
                m_renderer->SetIBLEnabled(false);
                m_currentSkyboxTheme = SkyboxTheme::Grassland;
                m_activeCubemapTheme = SkyboxTheme::Grassland;
                m_skyboxBlend = 0.0f;
                m_targetSkyboxBlend = 0.0f;
                ApplyEnvironmentBlendState();
                std::cout << "[GameScene] Initialized persistent Grassland/Forest skybox (skybox-day.png)." << std::endl;
                std::cout << "[Diagnostics] GPU Texture ID: " << m_grassEnvMap->GetEnvironmentCubemap()
                          << " | Skybox rendering enabled (ShowSkybox=true, IBL=false)." << std::endl;
            }
            else
            {
                std::cout << "[GameScene] Warning: Failed to load Grassland skybox." << std::endl;
            }
        }

        // Shared primitive cube mesh for 3D Kenney-style block geometry
        auto cubeMesh = std::shared_ptr<Aion::Mesh>(Aion::MeshFactory::CreateCube());

        // -------------------------------------------------------------
        // 1. Initialize Endless Level Progression & Starting Platform
        // -------------------------------------------------------------
        m_levelManager.Initialize(scene, config, cubeMesh);

        if (!m_levelManager.GetActiveSegments().empty() &&
            !m_levelManager.GetActiveSegments().front()->GetSceneObjects().empty())
        {
            m_mainPlatform = m_levelManager.GetActiveSegments().front()->GetSceneObjects().front();
        }

        std::cout << "[GameScene] Endless level progression initialized with "
                  << m_levelManager.GetActivePlatforms().size()
                  << " initial platforms across " << m_levelManager.GetActiveSegmentsCount()
                  << " active segments." << std::endl;

        // -------------------------------------------------------------
        // 2. Player Character (Kenney 3D Character)
        // -------------------------------------------------------------
        if (!charModel)
        {
            std::string charPath = ResolveAsset(m_config.Rendering.CharacterModelPath);
            std::cout << "[GameScene] Loading Kenney 3D player character: " << charPath << std::endl;
            charModel = Aion::AssetManager::LoadModel(charPath);
        }

        if (charModel)
        {
            // Preserve natural PBR albedo contrast on the character under linear HDR + ACES + SRGB
            // (avoiding linear emissive lift that gamma-encodes into a pale gray veil over dark features)
            for (const auto& mat : charModel->GetMaterials())
            {
                if (mat)
                {
                    mat->BaseColor = Aion::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
                    mat->RoughnessFactor = 0.55f;
                    mat->EmissiveFactor = Aion::Vector3(0.0f, 0.0f, 0.0f);
                }
            }

            m_player = Aion::ModelImporter::CreateModelObject(charModel);
            if (m_player)
            {
                m_player->SetName("Player");
                // Align visual model child nodes:
                // Unscaled model height is ~0.67 units, base at Y=0.
                // Scale factor 1.45 scales height to ~0.97 units (~1.0 unit player cube height).
                // Offset Y=-0.5 places character feet at bottom of collision box (currentPosition.y - 0.5).
                // Rotation 180 deg around Y aligns +Z glTF forward facing with -Z movement forward.
                for (const auto& child : m_player->GetChildren())
                {
                    if (child)
                    {
                        child->Transform.Position = Aion::Vector3(0.0f, -0.5f, 0.0f);
                        child->Transform.Rotation = Aion::Quaternion::FromEuler(0.0f, Aion::Math::Radians(180.0f), 0.0f);
                        child->Transform.Scale = Aion::Vector3(1.45f);
                    }
                }
            }
        }

        // Safe fallback to primitive 3D block if model loading failed
        if (!m_player)
        {
            m_player = std::make_shared<Aion::Object3D>("Player");

            auto playerMaterial = std::make_shared<Aion::Material>();
            playerMaterial->BaseColor = Aion::Vector4(1.0f, 0.48f, 0.12f, 1.0f); // Vibrant orange
            playerMaterial->MetallicFactor = 0.2f;
            playerMaterial->RoughnessFactor = 0.35f;

            m_player->AddComponent<Aion::MeshRenderer>(cubeMesh, playerMaterial);
        }

        // Position player on top of the central starting plaza
        m_player->Transform.Position = config.Player.SpawnPosition;
        m_player->Transform.Scale = Aion::Vector3(1.0f);

        m_playerController = m_player->AddComponent<PlayerController>(
            config.Player,
            m_levelManager.GetActivePlatforms(),
            config.Camera.YawDegrees);

        auto* animComp = m_player->GetComponent<Aion::AnimationComponent>();
        if (animComp)
        {
            m_playerAnimController = m_player->AddComponent<PlayerAnimationController>();
            m_playerAnimController->Initialize(m_playerController, animComp);
            std::cout << "[GameScene] Attached PlayerAnimationController with Kenney character model." << std::endl;
        }

        scene->Add(m_player);
        std::cout << "[GameScene] Player character spawned at ("
                  << config.Player.SpawnPosition.x << ", "
                  << config.Player.SpawnPosition.y << ", "
                  << config.Player.SpawnPosition.z << ")" << std::endl;


        // -------------------------------------------------------------
        // 3. Elevated Isometric 2.5D Camera
        // -------------------------------------------------------------
        m_cameraObject = std::make_shared<Aion::Object3D>("MainCamera");

        auto perspectiveCamera = std::make_unique<Aion::PerspectiveCamera>(
            config.Camera.Fov,
            aspectRatio,
            config.Camera.NearPlane,
            config.Camera.FarPlane);

        auto* cameraComponent = m_cameraObject->AddComponent<Aion::CameraComponent>(std::move(perspectiveCamera));

        m_followCamera = m_cameraObject->AddComponent<FollowCamera>(config.Camera);
        m_followCamera->SetTarget(m_player);

        scene->Add(m_cameraObject);
        scene->SetActiveCamera(cameraComponent);

        // -------------------------------------------------------------
        // 4. Initialize Game Over UI Overlay, Options UI, and Visual Effects System
        // -------------------------------------------------------------
        m_gameOverUI.Initialize();
        m_optionsUI.Initialize();
        m_touchControls.Initialize();
        m_vfxSystem.Initialize();
        m_vfxSystem.AttachToScene(scene);
        m_stageMilestoneTimer = 0.0f;
        m_lastDifficulty = 1;
        m_gameOverDuration = 0.0f;

        std::cout << "[GameScene] Elevated isometric camera initialized (Pitch="
                  << config.Camera.PitchDegrees << " deg, Yaw="
                  << config.Camera.YawDegrees << " deg, FOV="
                  << config.Camera.Fov << " deg)." << std::endl;

        // -------------------------------------------------------------
        // 5. Preload Gameplay Sound Effects
        // -------------------------------------------------------------
        m_jumpClip = Aion::AudioSystem::LoadClip(ResolveAsset(m_config.Audio.JumpSFXPath), Aion::AudioCategory::SFX, false);
        m_gameOverClip = Aion::AudioSystem::LoadClip(ResolveAsset(m_config.Audio.GameOverSFXPath), Aion::AudioCategory::SFX, false);
        m_retryClip = Aion::AudioSystem::LoadClip(ResolveAsset(m_config.Audio.RetrySFXPath), Aion::AudioCategory::SFX, false);
        m_gameOverSoundPlayed = false;
        m_optionsUI.SetFeedbackClip(m_retryClip);
        m_highestStageReached = std::max(1, m_saveManager.GetCheckpointLevel());
        m_gameOverUI.SetLatestStageReached(m_highestStageReached);
        std::cout << "[GameScene] Audio SFX clips loaded (Jump: " << (m_jumpClip ? "OK" : "FAILED")
                  << ", GameOver: " << (m_gameOverClip ? "OK" : "FAILED")
                  << ", Retry: " << (m_retryClip ? "OK" : "FAILED")
                  << ", Checkpoint Stage: " << m_highestStageReached << ")." << std::endl;

        std::cout << "[GameScene] Isometric scene setup complete. Initial state: Playing." << std::endl;
    }

    void GameScene::TriggerFall()
    {
        if (m_gameState != GameState::Playing)
        {
            return; // Trigger fall only once per run
        }

        m_gameState = GameState::Falling;
        m_fallTimer = 0.0f;
        m_deathCount++;

        // Stop accepting movement and jump input
        m_touchControls.ClearAllTouches();
        if (m_playerController)
        {
            m_playerController->SetInputEnabled(false);
            m_playerController->ClearTouchInput();
        }

        float playerY = m_player ? m_player->Transform.Position.y : 0.0f;
        std::cout << "[GameState] Transition: Playing -> Falling. Fall detected at Y="
                  << playerY << " (Death threshold: " << m_config.Player.FallDeathThreshold
                  << "). Movement/jump input and segment spawning paused." << std::endl;
    }

    void GameScene::TriggerGameOver()
    {
        if (m_gameState != GameState::Falling)
        {
            return;
        }

        m_gameState = GameState::GameOver;
        m_gameOverDuration = 0.0f;

        // Freeze player simulation cleanly
        if (m_playerController)
        {
            m_playerController->SetFrozen(true);
        }

        // Capture final run distance from HUD progress measurement
        m_finalRunDistance = m_levelManager.GetForwardProgress();

        // Update and persist best record before presenting final result
        m_isNewRecord = m_saveManager.TryUpdateBestDistance(m_finalRunDistance);

        // Trigger Game Over popup sound effect once
        if (m_gameOverClip && !m_gameOverSoundPlayed)
        {
            Aion::AudioSystem::PlayOneShot(m_gameOverClip, 1.0f);
            m_gameOverSoundPlayed = true;
        }

        std::cout << "[GameState] Transition: Falling -> GameOver. Simulation frozen cleanly."
                  << " Run distance: " << m_finalRunDistance << "m"
                  << (m_isNewRecord ? " (NEW RECORD!)" : "")
                  << ", Best record: " << m_saveManager.GetBestDistance() << "m. Game Over UI active."
                  << std::endl;
    }

    void GameScene::TriggerRetry(int targetStage)
    {
        if (m_gameState != GameState::GameOver)
        {
            return; // Disallow retry during Playing or Falling transition
        }

        if (targetStage <= 0)
        {
            targetStage = m_highestStageReached;
        }

        if (m_retryClip)
        {
            Aion::AudioSystem::PlayOneShot(m_retryClip, 1.0f);
        }

        ResetRun(targetStage);
        std::cout << "[GameState] Transition: GameOver -> Playing (Retry executed for Stage " << targetStage << ")." << std::endl;
    }

    void GameScene::ResetRun(int targetStage)
    {
        if (targetStage <= 0)
        {
            targetStage = 1;
        }

        std::cout << "[GameScene] Executing coordinated run reset to Stage " << targetStage << "..." << std::endl;

        // 1. Reset Game State & Counters
        m_gameState = GameState::Playing;
        m_fallTimer = 0.0f;
        m_gameOverDuration = 0.0f;
        m_stageMilestoneTimer = 0.0f;
        m_finalRunDistance = 0.0f;
        m_isNewRecord = false;
        m_gameOverSoundPlayed = false;
        m_retryCount++;
        m_vfxSystem.Reset();
        m_touchControls.Reset();

        Aion::Vector3 spawnPos = m_config.Player.SpawnPosition;
        if (targetStage > 1)
        {
            m_levelManager.ResetToStage(targetStage, spawnPos);
        }
        else
        {
            m_levelManager.Reset();
        }

        m_lastDifficulty = m_levelManager.GetCurrentDifficulty();

        // 2. Reset Player Kinematics, Velocity, and Orientation
        if (m_playerController && m_player)
        {
            m_playerController->ResetKinematics(spawnPos, -135.0f);
        }

        if (m_playerAnimController)
        {
            m_playerAnimController->Reset();
        }

        // 3. Restore Initial Camera Follow State & Offset
        if (m_followCamera)
        {
            m_followCamera->SnapToTarget();
        }

        // 4. Update main platform reference
        if (!m_levelManager.GetActiveSegments().empty() &&
            !m_levelManager.GetActiveSegments().front()->GetSceneObjects().empty())
        {
            m_mainPlatform = m_levelManager.GetActiveSegments().front()->GetSceneObjects().front();
        }

        // 5. Synchronize fresh active platforms with player collider
        if (m_playerController)
        {
            m_playerController->SetPlatforms(m_levelManager.GetActivePlatforms());
        }

        // 6. Synchronize skybox & lighting theme cleanly with reset stage difficulty
        SnapEnvironmentToStage(m_levelManager.GetCurrentDifficulty());

        std::cout << "[GameScene] Run reset complete. State: Playing. Restored to difficulty ("
                  << m_levelManager.GetDifficultyStageName(m_levelManager.GetCurrentDifficulty())
                  << ") with " << m_levelManager.GetActivePlatforms().size() << " initial platforms." << std::endl;
    }

    void GameScene::Update(float deltaTime, int screenWidth, int screenHeight)
    {
        // 0. Options Window Management
        if (m_optionsUI.IsOpen())
        {
            m_optionsUI.Update(deltaTime, screenWidth, screenHeight);
            return; // Gameplay and simulation remain completely frozen while Options is open
        }

        // Check entry points to open Options
        if (m_gameState == GameState::GameOver)
        {
            if (m_gameOverUI.CheckGameOverOptionsAction(screenWidth, screenHeight))
            {
                OpenOptions();
                return;
            }
        }
        else
        {
            if (m_gameOverUI.CheckHUDOptionsAction(screenWidth, screenHeight))
            {
                OpenOptions();
                return;
            }
        }

        // Update touch controls layout and input
        bool blockGameplayTouch = (m_gameState != GameState::Playing);
        m_touchControls.Update(deltaTime, screenWidth, screenHeight, blockGameplayTouch);

        if (m_playerController)
        {
            if (m_gameState == GameState::Playing)
            {
                m_playerController->SetTouchInput(
                    m_touchControls.GetForwardInput(),
                    m_touchControls.GetRightInput(),
                    m_touchControls.ConsumeJumpEdge());
            }
            else
            {
                m_playerController->ClearTouchInput();
            }
        }

        if (!m_player)
        {
            return;
        }

        // Decrement milestone feedback timer
        if (m_stageMilestoneTimer > 0.0f)
        {
            m_stageMilestoneTimer -= deltaTime;
        }

        // Detect jump and landing events for visual effects
        if (m_playerController)
        {
            Aion::Vector3 feetPos = m_player->Transform.Position;
            feetPos.y -= 0.5f;

            if (m_playerController->JustDoubleJumped())
            {
                m_vfxSystem.TriggerDoubleJumpBurst(feetPos);
                if (m_jumpClip)
                {
                    Aion::AudioSystem::PlayOneShot(m_jumpClip, 1.0f);
                }
            }
            else if (m_playerController->JustJumped())
            {
                m_vfxSystem.TriggerJumpDust(feetPos);
                if (m_jumpClip)
                {
                    Aion::AudioSystem::PlayOneShot(m_jumpClip, 1.0f);
                }
            }
            else if (m_playerController->JustLanded())
            {
                m_vfxSystem.TriggerLandingBurst(feetPos, m_playerController->GetVerticalVelocity());
            }
        }

        // 1. Playing State
        if (m_gameState == GameState::Playing)
        {
            // Reliable Fall Detection: Check if player falls below configurable world-space death threshold
            if (m_player->Transform.Position.y < m_config.Player.FallDeathThreshold)
            {
                TriggerFall();
                return;
            }

            // Normal progression: update segments and collision
            bool platformsChanged = m_levelManager.Update(m_player->Transform.Position);
            if (platformsChanged && m_playerController)
            {
                m_playerController->SetPlatforms(m_levelManager.GetActivePlatforms());
            }

            // Detect difficulty milestone progression
            int currentDiff = m_levelManager.GetCurrentDifficulty();
            if (currentDiff > m_lastDifficulty)
            {
                m_stageMilestoneTimer = 1.2f; // Trigger visual emphasis on HUD
                m_lastDifficulty = currentDiff;
            }

            if (currentDiff > m_highestStageReached)
            {
                m_highestStageReached = currentDiff;
                m_saveManager.SetCheckpointLevel(m_highestStageReached);
                m_saveManager.Save();
                m_gameOverUI.SetLatestStageReached(m_highestStageReached);
            }

            // Smoothly transition skybox & directional/ambient lighting across stage progression
            UpdateEnvironmentTransition(deltaTime, m_levelManager.GetCurrentDifficulty());
        }
        // 2. Falling State: Intentional graceful falling transition under natural gravity
        else if (m_gameState == GameState::Falling)
        {
            if (IsSkyboxTransitioning())
            {
                UpdateEnvironmentTransition(deltaTime, m_levelManager.GetCurrentDifficulty());
            }
            m_fallTimer += deltaTime;
            m_vfxSystem.TriggerFallingStreak(m_player->Transform.Position);

            // Physics continues naturally; no segment spawning or difficulty progression occurs
            if (m_fallTimer >= m_config.Player.FallTransitionDuration ||
                m_player->Transform.Position.y < m_config.Player.VoidFallLimit)
            {
                TriggerGameOver();
            }
        }
        // 3. GameOver State: Simulation is cleanly frozen; poll for Retry action
        else if (m_gameState == GameState::GameOver)
        {
            m_gameOverDuration += deltaTime;
            if (m_gameOverUI.CheckRetryAction(screenWidth, screenHeight))
            {
                int targetStage = m_gameOverUI.GetSelectedRetryStage();
                TriggerRetry(targetStage);
            }
        }

        // Update active visual effect particles
        m_vfxSystem.Update(deltaTime);
    }

    void GameScene::RenderUI(int windowWidth, int windowHeight)
    {
        // 1. Render 3D Visual Effects in world space before 2D screen UI
        if (m_cameraObject)
        {
            auto* camComp = m_cameraObject->GetComponent<Aion::CameraComponent>();
            if (camComp)
            {
                Aion::Matrix4 viewProj = camComp->GetProjectionMatrix() * camComp->GetViewMatrix();
                m_vfxSystem.Render(viewProj);
            }
        }

        // 2. Render 2D UI Overlay
        if (m_gameState == GameState::Playing || m_gameState == GameState::Falling)
        {
            m_gameOverUI.RenderHUD(
                windowWidth,
                windowHeight,
                m_levelManager.GetForwardProgress(),
                m_levelManager.GetCurrentDifficulty(),
                m_levelManager.GetDifficultyStageName(m_levelManager.GetCurrentDifficulty()),
                m_saveManager.GetBestDistance(),
                m_stageMilestoneTimer);

            // Render Touch Controls (Joystick, Jump, Toggle Button)
            m_touchControls.Render(windowWidth, windowHeight);
        }
        else if (m_gameState == GameState::GameOver)
        {
            m_gameOverUI.RenderGameOver(
                windowWidth,
                windowHeight,
                m_finalRunDistance,
                m_saveManager.GetBestDistance(),
                m_isNewRecord,
                m_levelManager.GetCompletedSegments(),
                m_levelManager.GetDifficultyStageName(m_levelManager.GetCurrentDifficulty()),
                m_gameOverDuration,
                m_highestStageReached);
        }

        // 3. Render Options Window on top if open
        if (m_optionsUI.IsOpen())
        {
            m_optionsUI.Render(windowWidth, windowHeight);
        }
    }

    void GameScene::ConfigureRendererPipeline()
    {
        if (!m_renderer)
        {
            return;
        }

        m_renderer->SetShadowsEnabled(m_config.Rendering.ShadowsEnabled);
        m_renderer->SetShadowBias(m_config.Rendering.ShadowBiasMax, m_config.Rendering.ShadowBiasMin);
        m_renderer->SetFrustumCullingEnabled(m_config.Performance.EnableFrustumCulling);
        m_renderer->SetHierarchicalBatchingEnabled(true);

        Aion::VisibilityConfig visConfig = m_renderer->GetVisibilityConfig();
        visConfig.EnableFrustumCulling = m_config.Performance.EnableFrustumCulling;
        visConfig.EnableInstanceOcclusionCulling = false;
        m_renderer->SetVisibilityConfig(visConfig);

        Aion::PostProcessingConfig postConfig{};
        postConfig.Enabled = m_config.Rendering.EnablePostProcessing;
        postConfig.PreferHDR = m_config.Rendering.PreferHDR;
        postConfig.ToneMapping.Enabled = true;
        postConfig.ToneMapping.Operator = Aion::ToneMappingOperator::ACES;
        postConfig.ToneMapping.Exposure = m_config.Rendering.Exposure;
        postConfig.ToneMapping.ColorSpace = Aion::OutputColorSpace::SRGB;
        postConfig.Bloom.Enabled = m_config.Rendering.EnableBloom;
        postConfig.Bloom.Threshold = m_config.Rendering.BloomThreshold;
        postConfig.Bloom.SoftKnee = m_config.Rendering.BloomSoftKnee;
        postConfig.Bloom.Intensity = m_config.Rendering.BloomIntensity;
        postConfig.Bloom.FilterRadius = m_config.Rendering.BloomFilterRadius;
        postConfig.Bloom.MaxMipLevels = m_config.Rendering.BloomMaxMipLevels;
        postConfig.SSAO.Enabled = m_config.Rendering.EnableSSAO;
        postConfig.Validate();
        m_renderer->SetPostProcessingConfig(postConfig);
    }

    void GameScene::SetSnowSkybox(std::shared_ptr<Aion::EnvironmentMap> snowEnvMap)
    {
        m_snowEnvMap = std::move(snowEnvMap);
        if (m_renderer && m_snowEnvMap && m_snowEnvMap->IsValid())
        {
            ApplyEnvironmentBlendState();
        }
    }

    void GameScene::SnapEnvironmentToStage(int difficulty)
    {
        if (!m_renderer)
        {
            return;
        }

        const bool wantSnow = (difficulty >= 4 && m_snowEnvMap && m_snowEnvMap->IsValid());
        m_targetSkyboxBlend = wantSnow ? 1.0f : 0.0f;
        m_skyboxBlend = m_targetSkyboxBlend;
        m_currentSkyboxTheme = wantSnow ? SkyboxTheme::Snow : SkyboxTheme::Grassland;
        ApplyEnvironmentBlendState();
    }

    void GameScene::UpdateEnvironmentTransition(float deltaTime, int difficulty)
    {
        if (!m_renderer)
        {
            return;
        }

        const bool snowReady = (m_snowEnvMap && m_snowEnvMap->IsValid());
        const bool wantSnow = (difficulty >= 4 && snowReady);
        const SkyboxTheme desiredTheme = wantSnow ? SkyboxTheme::Snow : SkyboxTheme::Grassland;

        if (desiredTheme != m_currentSkyboxTheme)
        {
            m_currentSkyboxTheme = desiredTheme;
            m_targetSkyboxBlend = wantSnow ? 1.0f : 0.0f;
            std::cout << "[GameScene] Starting smooth skybox & lighting transition toward "
                      << (wantSnow ? "Snow/Mountain alpine theme (skybox-morning.png)" : "Grassland theme (skybox-day.png)")
                      << " over " << m_config.Rendering.SkyboxTransitionDuration << "s." << std::endl;
        }
        else
        {
            m_targetSkyboxBlend = wantSnow ? 1.0f : 0.0f;
        }

        const float duration = std::max(0.05f, m_config.Rendering.SkyboxTransitionDuration);
        const float step = std::max(0.0f, deltaTime) / duration;
        if (std::abs(m_targetSkyboxBlend - m_skyboxBlend) <= step)
        {
            const bool wasTransitioning = IsSkyboxTransitioning();
            m_skyboxBlend = m_targetSkyboxBlend;
            if (wasTransitioning)
            {
                std::cout << "[GameScene] Completed smooth skybox & lighting transition (blend="
                          << m_skyboxBlend << ")." << std::endl;
            }
        }
        else if (m_skyboxBlend < m_targetSkyboxBlend)
        {
            m_skyboxBlend = std::min(1.0f, m_skyboxBlend + step);
        }
        else if (m_skyboxBlend > m_targetSkyboxBlend)
        {
            m_skyboxBlend = std::max(0.0f, m_skyboxBlend - step);
        }

        ApplyEnvironmentBlendState();
    }

    void GameScene::ApplyEnvironmentBlendState()
    {
        if (!m_renderer)
        {
            return;
        }

        const float t = std::clamp(m_skyboxBlend, 0.0f, 1.0f);
        const float smoothT = (t <= 0.0005f)
            ? 0.0f
            : ((t >= 0.9995f) ? 1.0f : (t * t * (3.0f - 2.0f * t)));

        // Synchronize directional sunlight direction, color, and sky ambient illumination smoothly
        const Aion::Vector3 lightDir = LerpVec3(
            m_config.Rendering.LightDirection.Normalized(),
            m_config.Rendering.SnowLightDirection.Normalized(),
            smoothT).Normalized();
        const Aion::Vector3 lightColor = LerpVec3(
            m_config.Rendering.LightColor,
            m_config.Rendering.SnowLightColor,
            smoothT);
        const Aion::Vector3 ambientColor = LerpVec3(
            m_config.Rendering.AmbientColor,
            m_config.Rendering.SnowAmbientColor,
            smoothT);

        m_renderer->SetLightDirection(lightDir);
        m_renderer->SetLightColor(lightColor);
        m_renderer->SetAmbientColor(ambientColor);

        const bool grassValid = (m_grassEnvMap && m_grassEnvMap->IsValid());
        const bool snowValid = (m_snowEnvMap && m_snowEnvMap->IsValid());
        if (smoothT <= 0.0005f)
        {
            if (grassValid && (m_activeCubemapTheme != SkyboxTheme::Grassland || m_renderer->IsEnvironmentTransitionActive()))
            {
                m_renderer->SetEnvironmentMap(m_grassEnvMap);
                m_activeCubemapTheme = SkyboxTheme::Grassland;
            }
            return;
        }

        if (smoothT >= 0.9995f)
        {
            if (snowValid && (m_activeCubemapTheme != SkyboxTheme::Snow || m_renderer->IsEnvironmentTransitionActive()))
            {
                m_renderer->SetEnvironmentMap(m_snowEnvMap);
                m_activeCubemapTheme = SkyboxTheme::Snow;
            }
            return;
        }

        if (grassValid && snowValid)
        {
            m_renderer->SetEnvironmentTransition(m_grassEnvMap, m_snowEnvMap, smoothT);
            m_activeCubemapTheme = (smoothT >= 0.5f) ? SkyboxTheme::Snow : SkyboxTheme::Grassland;
            return;
        }

        if (grassValid && m_activeCubemapTheme != SkyboxTheme::Grassland)
        {
            m_renderer->SetEnvironmentMap(m_grassEnvMap);
            m_activeCubemapTheme = SkyboxTheme::Grassland;
        }
        else if (snowValid && smoothT >= 0.5f && m_activeCubemapTheme != SkyboxTheme::Snow)
        {
            m_renderer->SetEnvironmentMap(m_snowEnvMap);
            m_activeCubemapTheme = SkyboxTheme::Snow;
        }
    }

    void GameScene::Shutdown()
    {
        if (m_aliveToken)
        {
            *m_aliveToken = false;
            m_aliveToken.reset();
        }
        if (m_renderer)
        {
            m_renderer->SetEnvironmentMap(nullptr);
        }

        m_jumpClip.reset();
        m_gameOverClip.reset();
        m_retryClip.reset();
        m_gameOverSoundPlayed = false;

        m_touchControls.Shutdown();
        m_gameOverUI.Shutdown();
        m_optionsUI.Shutdown();
        m_vfxSystem.Shutdown();
        m_levelManager.Shutdown();
        m_grassEnvMap.reset();
        m_snowEnvMap.reset();
        m_player.reset();
        m_mainPlatform.reset();
        m_cameraObject.reset();
        m_scene = nullptr;
        m_renderer = nullptr;
    }
} // namespace BlockJumper
