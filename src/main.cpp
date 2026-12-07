#include <iostream>
#include <cstring>
#include <cstdlib>
#include <string>

#include "game/BlockJumperApp.h"
#include "game/ResourcePath.h"

namespace
{
    void PrintUsage(const char* progName)
    {
        std::cout << "Block Jumper - Official Aion Engine SDK Showcase Example\n"
                  << "Usage: " << progName << " [OPTIONS]\n\n"
                  << "Options:\n"
                  << "  --vulkan             Force Vulkan rendering backend on desktop\n"
                  << "  --opengl             Force OpenGL rendering backend on desktop\n"
                  << "  --assets <path>      Explicit override for the runtime asset directory\n"
                  << "  --help, -h           Show this help message\n\n"
                  << "Environment Variables:\n"
                  << "  BLOCK_JUMPER_ASSETS_DIR  Override path to the assets directory\n"
                  << "  AION_ASSETS_DIR          Fallback path to the assets directory\n";
    }
} // namespace

int main(int argc, char** argv)
{
    std::string explicitAssetDir;
    Aion::GraphicsAPI backendOverride = Aion::GraphicsAPI::None;

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--vulkan") == 0)
        {
            backendOverride = Aion::GraphicsAPI::Vulkan;
        }
        else if (std::strcmp(argv[i], "--opengl") == 0)
        {
            backendOverride = Aion::GraphicsAPI::OpenGL;
        }
        else if ((std::strcmp(argv[i], "--assets") == 0 || std::strcmp(argv[i], "--asset-dir") == 0) && i + 1 < argc)
        {
            explicitAssetDir = argv[++i];
        }
        else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0)
        {
            PrintUsage(argv[0]);
            return 0;
        }
    }

    // Initialize portable resource discovery before creating the application
    BlockJumper::ResourcePath::Initialize(explicitAssetDir, argv[0]);

    BlockJumper::BlockJumperApp app(backendOverride);

    if (!app.IsRunning())
    {
        std::cerr << "[BlockJumper] Error: Failed to initialize application graphics context." << std::endl;
        std::cerr << "[BlockJumper] Actionable Requirements: An active display server and a compatible Vulkan, OpenGL 3.3+, or WebGL 2.0 GPU driver are required." << std::endl;
        return 1;
    }

    app.Run();

    return 0;
}
