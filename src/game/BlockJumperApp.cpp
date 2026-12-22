#include "BlockJumperApp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include "Aion/Assets/AssetManager.h"
#include "Aion/Assets/Image.h"
#include "Aion/Assets/SVGImporter.h"
#include "Aion/Audio/AudioClip.h"
#include "Aion/Audio/AudioSource.h"
#include "Aion/Audio/AudioSystem.h"
#include "Aion/Core/Input.h"
#include "Aion/Core/KeyCodes.h"
#include "Aion/Core/TaskSystem.h"
#include "Aion/Core/Time.h"
#include "Aion/Core/Window.h"
#include "Aion/Renderer/EnvironmentMap.h"
#include "Aion/Renderer/Renderer.h"
#include "ui/LoadingScreen.h"
#include "ResourcePath.h"

namespace BlockJumper
{
    Aion::GraphicsAPI BlockJumperApp::ResolveGraphicsBackend(Aion::GraphicsAPI backendOverride)
    {
        if (backendOverride != Aion::GraphicsAPI::None)
        {
            return backendOverride;
        }
#if defined(__EMSCRIPTEN__)
        return Aion::GraphicsAPI::WebGL2;
#elif defined(_WIN32)
        return Aion::GraphicsAPI::Vulkan;
#else
        return Aion::GraphicsAPI::OpenGL;
#endif
    }

    BlockJumperApp::BlockJumperApp(Aion::GraphicsAPI backendOverride)
        : Aion::Application(Aion::ApplicationSpecification{
            .Name = GameConfig::DefaultWindow.Title,
            .Width = GameConfig::DefaultWindow.Width,
            .Height = GameConfig::DefaultWindow.Height,
            .VSync = GameConfig::DefaultWindow.VSync,
            .Backend = ResolveGraphicsBackend(backendOverride)
        })
    {
    }

    BlockJumperApp::~BlockJumperApp()
    {
        std::cout << "[BlockJumperApp] Destructor started." << std::endl;
        if (m_bgmSource)
        {
            m_bgmSource->Stop();
            m_bgmSource.reset();
        }
        m_bgmClip.reset();
        m_gameScene.Shutdown();
        m_loadingScreen.Shutdown();
        m_grassEnvMap.reset();
        m_snowEnvMap.reset();
        m_charModel.reset();
        Aion::SVGImporter::ClearCache();
        std::cout << "[BlockJumperApp] Destructor completed." << std::endl;
    }

    void BlockJumperApp::StartBackgroundMusic()
    {
        if (m_bgmSource && !m_bgmSource->IsPlaying())
        {
            m_bgmSource->Play();
            std::cout << "[BlockJumperApp] Background music playback started." << std::endl;
        }
    }

    void BlockJumperApp::OnCreate()
    {
        std::cout << "========================================" << std::endl;
        std::cout << " Block Jumper - Isometric 2.5D Showcase" << std::endl;
        std::cout << "========================================" << std::endl;

        // 1. Validate Window, Graphics Context, and Renderer Subsystem
        if (!IsRunning() || !GetWindow() || !GetWindow()->IsValid() || !GetRenderer())
        {
            std::cerr << "[BlockJumperApp] Critical Error: Application failed to initialize window, graphics context, or renderer." << std::endl;
            std::cerr << "[BlockJumperApp] Actionable Requirement: Ensure a compatible Vulkan, OpenGL 3.3+, or WebGL 2.0 GPU driver and active display server are available." << std::endl;
            m_lifecycleState = AppLifecycleState::StartupLoading;
            m_loadingPhase = LoadingPhase::Failed;
            m_loadingFailed = true;
            m_errorMessage = "GRAPHICS CONTEXT INITIALIZATION FAILED";
            return;
        }

        Aion::AssetManager::SetAssetLoadingMode(Aion::AssetLoadingMode::Production);
        const char* backendName = "OpenGL";
        if (GetRenderer()->GetBackendAPI() == Aion::GraphicsAPI::Vulkan)
        {
            backendName = "Vulkan";
        }
        else if (GetRenderer()->GetBackendAPI() == Aion::GraphicsAPI::WebGL2)
        {
            backendName = "WebGL2";
        }
        std::cout << "[BlockJumperApp] Active graphics backend: " << backendName << std::endl;

        // 2. Validate Audio Subsystem
        if (!Aion::AudioSystem::IsInitialized())
        {
            std::cerr << "[BlockJumperApp] Warning: Audio subsystem is uninitialized. Running in silent audio mode." << std::endl;
        }

        // Initialize centralized audio configuration and preload BGM
        m_gameScene.GetSaveManager().Load();
        float masterVol = m_gameScene.GetSaveManager().GetMasterVolume();
        float musicVol = m_gameScene.GetSaveManager().GetMusicVolume();
        float sfxVol = m_gameScene.GetSaveManager().GetSFXVolume();

        Aion::AudioSystem::SetCategoryVolume(Aion::AudioCategory::Master, masterVol);
        Aion::AudioSystem::SetCategoryVolume(Aion::AudioCategory::Music, musicVol);
        Aion::AudioSystem::SetCategoryVolume(Aion::AudioCategory::SFX, sfxVol);

        m_config.Audio.MasterVolume = masterVol;
        m_config.Audio.MusicVolume = musicVol;
        m_config.Audio.SFXVolume = sfxVol;

        std::cout << "[BlockJumperApp] Audio initialized with persisted volumes (Master: "
                  << static_cast<int>(std::round(masterVol * 100.0f)) << "%, Music: "
                  << static_cast<int>(std::round(musicVol * 100.0f)) << "%, SFX: "
                  << static_cast<int>(std::round(sfxVol * 100.0f)) << "%)." << std::endl;

        std::string bgmPath = ResolveAsset(m_config.Audio.BackgroundMusicPath);
        std::cout << "[BlockJumperApp] Preloading background music stream: " << bgmPath << std::endl;
        m_bgmClip = Aion::AudioSystem::LoadClip(bgmPath, Aion::AudioCategory::Music, true);
        if (m_bgmClip && m_bgmClip->IsValid())
        {
            m_bgmSource = std::make_unique<Aion::AudioSource>(m_bgmClip);
            m_bgmSource->SetLooping(true);
            m_bgmSource->SetVolume(1.0f);
            std::cout << "[BlockJumperApp] Background music prepared successfully." << std::endl;
        }
        else
        {
            std::cerr << "[BlockJumperApp] Warning: Failed to load background music: " << bgmPath << std::endl;
        }

        // Configure polished directional lighting, visibility, and HDR post-processing
        if (GetRenderer())
        {
            GetRenderer()->SetLightDirection(m_config.Rendering.LightDirection.Normalized());
            GetRenderer()->SetLightColor(m_config.Rendering.LightColor);
            GetRenderer()->SetAmbientColor(m_config.Rendering.AmbientColor);
            GetRenderer()->SetShadowsEnabled(m_config.Rendering.ShadowsEnabled);
            GetRenderer()->SetShadowBias(m_config.Rendering.ShadowBiasMax, m_config.Rendering.ShadowBiasMin);
            GetRenderer()->SetFrustumCullingEnabled(m_config.Performance.EnableFrustumCulling);
            GetRenderer()->SetHierarchicalBatchingEnabled(true);

            Aion::VisibilityConfig visConfig = GetRenderer()->GetVisibilityConfig();
            visConfig.EnableFrustumCulling = m_config.Performance.EnableFrustumCulling;
            visConfig.EnableInstanceOcclusionCulling = false;
            GetRenderer()->SetVisibilityConfig(visConfig);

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
            GetRenderer()->SetPostProcessingConfig(postConfig);
        }

        // Initialize dedicated full-screen startup loading presentation layer
        m_loadingScreen.Initialize();
        m_lifecycleState = AppLifecycleState::StartupLoading;
        m_loadingPhase = LoadingPhase::Begin;
        m_loadingProgress = 0.05f;
        m_loadingStatus = "PREPARING APPLICATION...";
        m_fadeAlpha = 1.0f;
        m_grassSkyboxReady.store(false);

        std::cout << "[StartupLoading] Application window created. Starting startup loading sequence..." << std::endl;
        std::cout << "[StartupLoading] Loading screen presentation layer initialized." << std::endl;
    }

    void BlockJumperApp::OnUpdate()
    {
        float dt = Aion::Time::GetDeltaTime();
        if (dt > 0.05f)
        {
            dt = 0.05f;
        }

        int winW = 1280;
        int winH = 720;
        float aspect = 1280.0f / 720.0f;
        if (GetWindow())
        {
            winW = GetWindow()->GetWidth();
            winH = GetWindow()->GetHeight();
            if (winH > 0)
            {
                aspect = static_cast<float>(winW) / static_cast<float>(winH);
            }
        }

        // -------------------------------------------------------------
        // 1. Startup Loading Lifecycle: asynchronous asset staging
        // -------------------------------------------------------------
        if (m_lifecycleState == AppLifecycleState::StartupLoading)
        {
            if (Aion::Input::GetKey(Aion::Key::Escape) && m_loadingFailed)
            {
                Close();
                return;
            }

            if (m_loadingFailed)
            {
                return; // Keep loading screen error visible; do not proceed
            }

            if (m_loadingPhase == LoadingPhase::Begin)
            {
                m_loadingStatus = "LOADING SKYBOX ENVIRONMENT...";
                m_loadingProgress = 0.20f;
                m_loadingPhase = LoadingPhase::LoadingSkybox;

                std::string grassSkyPath = ResolveAsset(m_config.Rendering.GrassSkyboxPath);
                std::string snowSkyPath = ResolveAsset(m_config.Rendering.SnowSkyboxPath);

                std::cout << "[StartupLoading] Asynchronously loading required Grassland skybox: " << grassSkyPath << std::endl;

                // Async decode of required Grassland skybox on TaskSystem worker thread
                Aion::TaskSystem::Run([this, grassSkyPath]() {
                    std::cout << "[StartupLoading Worker] Starting linearized skybox load for: " << grassSkyPath << std::endl;
                    auto grassImage = GameScene::LoadLinearizedSkyboxImage(grassSkyPath);
                    std::cout << "[StartupLoading Worker] Skybox load returned for: " << grassSkyPath
                              << " | Valid: " << (grassImage && grassImage->IsValid()) << std::endl;
                    Aion::TaskSystem::PostToMainThread([this, grassImage, grassSkyPath]() {
                        std::cout << "[StartupLoading Main] PostToMainThread callback executing for Grassland skybox." << std::endl;
                        if (grassImage && grassImage->IsValid())
                        {
                            m_grassEnvMap = Aion::EnvironmentMap::CreateFromImage(grassImage);
                            std::cout << "[StartupLoading] Primary Grassland skybox GPU cubemap created on main thread." << std::endl;
                            m_grassSkyboxReady.store(true);
                        }
                        else
                        {
                            std::cerr << "[StartupLoading ERROR] Failed to load Grassland skybox image: " << grassSkyPath << std::endl;
                            m_loadingFailed = true;
                            m_errorMessage = "FAILED TO LOAD SKYBOX ASSET";
                        }
                    });
                });

                // Async decode of secondary Snow skybox in background (optional resource)
                Aion::TaskSystem::Run([this, snowSkyPath]() {
                    auto snowImage = GameScene::LoadLinearizedSkyboxImage(snowSkyPath);
                    Aion::TaskSystem::PostToMainThread([this, snowImage]() {
                        if (snowImage && snowImage->IsValid())
                        {
                            m_snowEnvMap = Aion::EnvironmentMap::CreateFromImage(snowImage);
                            m_gameScene.SetSnowSkybox(m_snowEnvMap);
                            std::cout << "[StartupLoading] Secondary Snow skybox GPU cubemap initialized in background." << std::endl;
                        }
                    });
                });
            }
            else if (m_loadingPhase == LoadingPhase::LoadingSkybox)
            {
                if (m_grassSkyboxReady.load())
                {
                    if (GetRenderer() && m_grassEnvMap && m_grassEnvMap->IsValid())
                    {
                        GetRenderer()->SetEnvironmentMap(m_grassEnvMap);
                        GetRenderer()->SetShowSkybox(true);
                        GetRenderer()->SetIBLEnabled(false);
                    }

                    m_loadingProgress = 0.50f;
                    m_loadingStatus = "LOADING CHARACTER MODEL...";
                    m_loadingPhase = LoadingPhase::LoadingCharacter;
                    std::cout << "[StartupLoading] Grassland skybox ready. Now loading character model..." << std::endl;
                }
            }
            else if (m_loadingPhase == LoadingPhase::LoadingCharacter)
            {
                std::string charPath = ResolveAsset(m_config.Rendering.CharacterModelPath);
                std::cout << "[StartupLoading] Loading Kenney 3D character: " << charPath << std::endl;
                m_charModel = Aion::AssetManager::LoadModel(charPath);

                if (!m_charModel)
                {
                    std::cerr << "[StartupLoading ERROR] Failed to load character model: " << charPath << std::endl;
                    m_loadingFailed = true;
                    m_errorMessage = "FAILED TO LOAD CHARACTER MODEL";
                    return;
                }

                m_loadingProgress = 0.75f;
                m_loadingStatus = "INITIALIZING LEVEL SEGMENTS...";
                m_loadingPhase = LoadingPhase::InitializingLevel;
                std::cout << "[StartupLoading] Character model loaded. Initializing level geometry..." << std::endl;
            }
            else if (m_loadingPhase == LoadingPhase::InitializingLevel)
            {
                m_gameScene.SetupWithPreloaded(
                    GetScene(), m_config, aspect, GetRenderer(),
                    m_grassEnvMap, m_snowEnvMap, m_charModel, false);

                m_loadingProgress = 0.95f;
                m_loadingStatus = "FINALIZING SCENE...";
                m_loadingPhase = LoadingPhase::FinalizingScene;
                std::cout << "[StartupLoading] Level geometry initialized. Verifying scene..." << std::endl;
            }
            else if (m_loadingPhase == LoadingPhase::FinalizingScene)
            {
                if (!m_gameScene.GetPlayer() || !m_gameScene.GetCameraObject())
                {
                    std::cerr << "[StartupLoading ERROR] Scene initialization verification failed!" << std::endl;
                    m_loadingFailed = true;
                    m_errorMessage = "SCENE VERIFICATION FAILED";
                    return;
                }

                m_loadingProgress = 1.0f;
                m_loadingStatus = "READY!";
                m_loadingPhase = LoadingPhase::Ready;
                std::cout << "[StartupLoading] All required startup resources and game scene ready (100%)." << std::endl;
            }
            else if (m_loadingPhase == LoadingPhase::Ready)
            {
                m_lifecycleState = AppLifecycleState::FadingOut;
                m_fadeTimer = 0.0f;
                m_fadeDuration = 0.45f;
                m_fadeAlpha = 1.0f;
                std::cout << "[StartupLoading] Beginning smooth fade-out transition (duration: 0.45s)..." << std::endl;
            }

            return; // Gameplay input and physics updates remain blocked during startup loading
        }
        // -------------------------------------------------------------
        // 2. Fading Out State: smooth fade-out reveals the game scene
        // -------------------------------------------------------------
        else if (m_lifecycleState == AppLifecycleState::FadingOut)
        {
            m_fadeTimer += dt;
            m_fadeAlpha = 1.0f - std::clamp(m_fadeTimer / m_fadeDuration, 0.0f, 1.0f);

            // Gameplay input remains disabled during fade-out
            if (m_fadeTimer >= m_fadeDuration)
            {
                m_lifecycleState = AppLifecycleState::ActiveGameplay;
                m_fadeAlpha = 0.0f;
                StartBackgroundMusic();
                std::cout << "[StartupLoading] Loading screen fade-out complete. Gameplay active." << std::endl;
                std::cout << "[BlockJumperApp] Direct Controls:" << std::endl;
                std::cout << "  - W / Up Arrow:    Move forward relative to camera" << std::endl;
                std::cout << "  - S / Down Arrow:  Move backward relative to camera" << std::endl;
                std::cout << "  - A / Left Arrow:  Move left relative to camera" << std::endl;
                std::cout << "  - D / Right Arrow: Move right relative to camera" << std::endl;
                std::cout << "  - Space:           Jump" << std::endl;
            }
            return;
        }

        // -------------------------------------------------------------
        // 3. Active Gameplay State
        // -------------------------------------------------------------
        if (m_bgmSource && !m_bgmSource->IsPlaying() && !m_bgmSource->IsPaused())
        {
            m_bgmSource->Play();
        }
        m_gameScene.Update(dt, winW, winH);
    }

    void BlockJumperApp::RenderPresentationLayers(int winW, int winH, float dt)
    {
        // 1. Startup Loading State: Render full-screen blocking loading screen
        if (m_lifecycleState == AppLifecycleState::StartupLoading)
        {
            m_loadingScreen.Render(
                winW, winH, 1.0f, m_loadingProgress, m_loadingStatus, m_errorMessage, dt);
            return;
        }

        // 2. Fading Out State: Game scene is rendered underneath; loading screen blends over it
        if (m_lifecycleState == AppLifecycleState::FadingOut)
        {
            m_gameScene.RenderUI(winW, winH);

            m_loadingScreen.Render(
                winW, winH, m_fadeAlpha, 1.0f, "READY!", "", dt);
            return;
        }

        // 3. Active Gameplay State: Render world VFX and HUD
        m_gameScene.RenderUI(winW, winH);
    }

    void BlockJumperApp::OnOverlayRender()
    {
        int winW = 1280;
        int winH = 720;
        if (GetWindow())
        {
            winW = GetWindow()->GetWidth();
            winH = GetWindow()->GetHeight();
        }

        float dt = Aion::Time::GetDeltaTime();
        RenderPresentationLayers(winW, winH, dt);
    }

    void BlockJumperApp::OnRender()
    {
    }

    void BlockJumperApp::OnDestroy()
    {
        std::cout << "[BlockJumperApp] Shutting down cleanly." << std::endl;
        if (m_bgmSource)
        {
            m_bgmSource->Stop();
            m_bgmSource.reset();
        }
        m_bgmClip.reset();
        m_gameScene.Shutdown();
        m_loadingScreen.Shutdown();
        m_grassEnvMap.reset();
        m_snowEnvMap.reset();
        m_charModel.reset();
    }

} // namespace BlockJumper
