// AppHost.cpp
#include "dfsimulatorc++/AppHost.h"

#include <dfsimulatorc++/imgui/imgui_impl_glfw.h>
#include <dfsimulatorc++/imgui/imgui_impl_opengl3.h>
#include <dfsimulatorc++/imgui/imgui.h>
#include <dfsimulatorc++/imgui/implot.h>

#include <iostream>

namespace dfsim_ui {

AppHost::~AppHost() {
    if (window_) {
        renderer_.shutdown();
        ImPlot::DestroyContext();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window_);
        glfwTerminate();
        window_ = nullptr;
    }
}

void AppHost::glfwErrorCallback(int error, const char* description) {
    std::cerr << "[GLFW Error " << error << "]: " << description << "\n";
}

void AppHost::framebufferSizeCallback(GLFWwindow* window, int width, int height) {
    auto* self = static_cast<AppHost*>(glfwGetWindowUserPointer(window));
    glViewport(0, 0, width, height);
    if (self) self->camera_.setViewport(width, height);
}

void AppHost::scrollCallback(GLFWwindow* window, double /*xoffset*/, double yoffset) {
    if (ImGui::GetIO().WantCaptureMouse) return;
    auto* self = static_cast<AppHost*>(glfwGetWindowUserPointer(window));
    if (self) self->camera_.onMouseScroll(yoffset);
}

void AppHost::keyCallback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    if (ImGui::GetIO().WantCaptureKeyboard) return;
    auto* self = static_cast<AppHost*>(glfwGetWindowUserPointer(window));
    if (!self || !self->activeChapter_) return;

    if (action == GLFW_PRESS) {
        if (key == GLFW_KEY_SPACE) {
            self->activeChapter_->togglePause();
        } else if (key == GLFW_KEY_TAB) {
            self->camera_.toggleMode(); // Instant 2D <-> 3D switch during live playback!
        } else if (key == GLFW_KEY_T) {
            self->activeChapter_->resetSimTime();
            self->activeChapter_->reset();
        } else {
            self->activeChapter_->onKeyPressed(key);
        }
    }
}

int AppHost::run(ChapterBase& chapter, int width, int height) {
    activeChapter_ = &chapter;
    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit()) return -1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    window_ = glfwCreateWindow(width, height, chapter.getWindowTitle().c_str(), nullptr, nullptr);
    if (!window_) {
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1); // VSync
    glfwSetWindowUserPointer(window_, this);
    glfwSetFramebufferSizeCallback(window_, framebufferSizeCallback);
    glfwSetScrollCallback(window_, scrollCallback);
    glfwSetKeyCallback(window_, keyCallback);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "[AppHost] Failed to initialize GLAD OpenGL 3.3 loader.\n";
        return -1;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);

    // Initialize Dear ImGui v1.93 + ImPlot v1.1
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window_, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    camera_.setViewport(width, height);
    renderer_.init();
    chapter.onInit(camera_);

    double lastFrameTime = glfwGetTime();
    double accumulator = 0.0;
    constexpr double kFixedStep = 0.002; // 500 Hz double-precision physics step

    while (!glfwWindowShouldClose(window_)) {
        glfwPollEvents();

        double now = glfwGetTime();
        double frameDt = std::min(0.05, now - lastFrameTime);
        lastFrameTime = now;

        // Handle held keys (e.g., continuous force application in Halliday mechanics scenes)
        if (!ImGui::GetIO().WantCaptureKeyboard) {
            for (int k : {GLFW_KEY_A, GLFW_KEY_S, GLFW_KEY_D, GLFW_KEY_F, GLFW_KEY_G, GLFW_KEY_W}) {
                if (glfwGetKey(window_, k) == GLFW_PRESS) {
                    chapter.onKeyHeld(k, frameDt);
                }
            }
        }

        // Mouse camera drag (orbit in 3D, pan in 2D) & left-click object picking
        if (!ImGui::GetIO().WantCaptureMouse) {
            bool leftDown  = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
            bool rightDown = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
            double mx = 0.0, my = 0.0;
            glfwGetCursorPos(window_, &mx, &my);

            // Track press-to-release distance to distinguish a click from a camera drag
            static bool wasLeftDown = false;
            static double clickStartX = 0.0, clickStartY = 0.0;

            if (leftDown && !wasLeftDown) {
                clickStartX = mx;
                clickStartY = my;
            } else if (!leftDown && wasLeftDown) {
                double dx = mx - clickStartX;
                double dy = my - clickStartY;
                if ((dx * dx + dy * dy) < 16.0) { // < 4 pixels movement = click
                    dfsim::Vec3d rayOrigin, rayDir;
                    camera_.screenToWorldRay(mx, my, rayOrigin, rayDir);
                    chapter.onMouseClick(rayOrigin, rayDir, camera_.is2D());
                }
            }
            wasLeftDown = leftDown;

            if (leftDown || rightDown) {
                if (isDragging_) {
                    camera_.onMouseDrag(mx - lastMouseX_, my - lastMouseY_, rightDown);
                }
                isDragging_ = true;
                lastMouseX_ = mx;
                lastMouseY_ = my;
            } else {
                isDragging_ = false;
            }
        } else {
            isDragging_ = false;
        }

        // Fixed-timestep physics update
        if (!chapter.isPaused()) {
            accumulator += frameDt;
            while (accumulator >= kFixedStep) {
                chapter.stepPhysics(kFixedStep);
                chapter.advanceSimTime(kFixedStep);
                accumulator -= kFixedStep;
            }
        }

        // Render OpenGL 3.3 Scene (Dark charcoal background matching Box2D Testbed)
        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window_, &fbW, &fbH);
        glViewport(0, 0, fbW, fbH);
        glClearColor(0.20f, 0.20f, 0.21f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        renderer_.beginFrame(camera_);
        chapter.renderWorld(renderer_, camera_);

        // Start ImGui + ImPlot Frame
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // 1. Top-left transparent Box2D-style telemetry HUD
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.0f);
        ImGui::Begin("TelemetryHUD", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
        ImGui::TextColored(ImVec4(0.85f, 0.85f, 0.85f, 1.0f), "%s", chapter.getChapterHeading().c_str());
        if (chapter.isPaused()) {
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "****PAUSED**** (Space to Resume | Tab for 2D/3D)");
        }
        ImGui::Text("Time (in seconds) = %.6f", chapter.getSimTime());
        chapter.renderTelemetryHUD();
        ImGui::End();

        // 2. Interactive Simulation & 2D/3D View Controls Window
        ImGui::SetNextWindowPos(ImVec2(12, 230), ImGuiCond_FirstUseEver);
        ImGui::Begin("Simulation & View Controls", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        if (ImGui::Button(chapter.isPaused() ? "Play (Space)" : "Pause (Space)")) {
            chapter.togglePause();
        }
        ImGui::SameLine();
        if (ImGui::Button("Step")) {
            chapter.setPaused(true);
            chapter.stepPhysics(kFixedStep);
            chapter.advanceSimTime(kFixedStep);
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset (T)")) {
            chapter.resetSimTime();
            chapter.reset();
        }

        // 1-Click Live 2D / 3D Switcher
        ImGui::Separator();
        bool is2D = camera_.is2D();
        if (ImGui::RadioButton("2D Orthographic", is2D)) {
            camera_.setMode(ViewMode::Mode2D);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("3D Perspective", !is2D)) {
            camera_.setMode(ViewMode::Mode3D);
        }
        ImGui::Separator();

        chapter.renderControlsWindow(camera_);
        ImGui::End();

        // 3. Real-Time ImPlot Graphs Window
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(fbW) - 520.0f, 12.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(500.0f, 420.0f), ImGuiCond_FirstUseEver);
        ImGui::Begin("Real-Time Physics Plots (ImPlot)");
        chapter.renderPlotsWindow();
        ImGui::End();

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window_);
    }

    return 0;
}

} // namespace dfsim_ui
