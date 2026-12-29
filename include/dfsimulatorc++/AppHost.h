// AppHost.h
#pragma once

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "ChapterBase.h"
#include "Camera.h"
#include "Renderer.h"

namespace dfsim_ui {

class AppHost {
public:
    AppHost() = default;
    ~AppHost();

    int run(ChapterBase& chapter, int width = 1440, int height = 840);

private:
    static void glfwErrorCallback(int error, const char* description);
    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);
    static void scrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);

    GLFWwindow* window_ = nullptr;
    Camera camera_;
    Renderer renderer_;
    ChapterBase* activeChapter_ = nullptr;

    bool isDragging_ = false;
    double lastMouseX_ = 0.0;
    double lastMouseY_ = 0.0;
};

} // namespace dfsim_ui
