#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "Camera.h"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <iostream>
#include <random>
#include <vector>

namespace
{
    constexpr float kWheelRadius = 0.55f;
    constexpr float kWheelWidth = 0.45f;
    constexpr float kBodyLength = 4.2f;
    constexpr float kBodyWidth = 1.8f;
    constexpr float kBodyHeight = 0.5f;
    constexpr float kBodyY = kWheelRadius + kBodyHeight * 0.5f;
    constexpr float kWheelY = kWheelRadius;
    constexpr float kWheelX = kBodyWidth * 0.5f + 0.1f;
    constexpr float kAxleZ = kBodyLength * 0.5f - 0.3f;
    constexpr float kMaxSteer = 30.0f;

    constexpr float kTrackMajor = 24.0f;
    constexpr float kTrackMinor = 13.0f;
    constexpr float kTrackRoadWidth = 5.5f;
    constexpr float kWallWidth = 0.6f;
    constexpr float kWallHeight = 0.9f;
    constexpr float kWallLength = 2.6f;
    constexpr int kWallSegments = 40;

    constexpr int kObstacleCount = 20;
    constexpr float kObstacleSize = 0.65f;
    constexpr float kBoostDuration = 2.0f;
    constexpr float kBoostRespawn = 3.0f;

    const char* vertexShaderSource = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;

out vec3 vFragPos;
out vec3 vNormal;
out vec3 vColor;

void main()
{
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vFragPos = vec3(worldPos);
    vNormal = mat3(transpose(inverse(uModel))) * aNormal;
    vColor = aColor;
    gl_Position = uProjection * uView * worldPos;
})";

    const char* fragmentShaderSource = R"(#version 330 core
in vec3 vNormal;
in vec3 vFragPos;
in vec3 vColor;

uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform vec3 uCamPos;
uniform vec3 uSpotPos;
uniform vec3 uSpotDir;
uniform vec3 uSpotColor;
uniform float uSpotInnerCutoff;
uniform float uSpotOuterCutoff;
uniform int uSpotOn;
uniform float uShininess;
uniform int uOverrideColor;
uniform vec3 uColorOverride;

out vec4 FragColor;

void main()
{
    vec3 baseColor = (uOverrideColor == 1) ? uColorOverride : vColor;
    vec3 normal = normalize(vNormal);
    vec3 viewDir = normalize(uCamPos - vFragPos);

    vec3 ambient = 0.2 * baseColor;

    vec3 lightDir = normalize(-uLightDir);
    float diff = max(dot(normal, lightDir), 0.0);
    vec3 halfDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfDir), 0.0), uShininess);
    vec3 diffuse = diff * uLightColor * baseColor;
    vec3 specular = spec * uLightColor;

    vec3 result = ambient + diffuse + specular;

    if (uSpotOn == 1)
    {
        vec3 toLight = normalize(uSpotPos - vFragPos);
        float theta = dot(toLight, normalize(-uSpotDir));
        float intensity = smoothstep(uSpotOuterCutoff, uSpotInnerCutoff, theta);

        float diffSpot = max(dot(normal, toLight), 0.0);
        vec3 halfDirSpot = normalize(toLight + viewDir);
        float specSpot = pow(max(dot(normal, halfDirSpot), 0.0), uShininess);

        vec3 diffuseSpot = diffSpot * uSpotColor * baseColor;
        vec3 specularSpot = specSpot * uSpotColor;

        result += intensity * (diffuseSpot + specularSpot);
    }

    FragColor = vec4(result, 1.0);
})";

    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec3 color;
    };

    struct Car
    {
        glm::vec3 position = glm::vec3(kTrackMajor - 1.5f, 0.0f, 0.0f);
        float yaw = 0.0f;
        float speed = 6.0f;
        float turnSpeed = 80.0f;
        float wheelSpin = 0.0f;
        float steerAngle = 0.0f;
        float boostTime = 0.0f;
    };

    struct Obstacle
    {
        glm::vec3 position = glm::vec3(0.0f);
        glm::vec3 color = glm::vec3(1.0f);
        bool isGreen = false;
        bool active = true;
        float respawnTimer = 0.0f;
    };

    struct TrackWall
    {
        glm::mat4 model = glm::mat4(1.0f);
        glm::vec3 color = glm::vec3(0.32f);
    };

    class MatrixStack
    {
    public:
        void push(const glm::mat4& matrix)
        {
            m_stack.push_back(m_stack.back() * matrix);
        }

        void pop()
        {
            m_stack.pop_back();
        }

        const glm::mat4& top() const
        {
            return m_stack.back();
        }

    private:
        std::vector<glm::mat4> m_stack = std::vector<glm::mat4>(1, glm::mat4(1.0f));
    };

    OrbitCamera g_camera;

    double g_lastMouseX = 0.0;
    double g_lastMouseY = 0.0;
    bool g_firstMouse = true;
    bool g_headlightOn = true;
    bool g_lWasPressed = false;

    std::mt19937 g_rng(std::random_device{}());
}

static GLuint compileShader(GLenum type, const char* source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success == GL_FALSE)
    {
        char infoLog[512];
        glGetShaderInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
        std::cerr << "Shader compilation failed: " << infoLog << std::endl;
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint createShaderProgram()
{
    GLuint vertexShader = compileShader(GL_VERTEX_SHADER, vertexShaderSource);
    GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentShaderSource);

    GLuint program = glCreateProgram();
    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);

    GLint success = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (success == GL_FALSE)
    {
        char infoLog[512];
        glGetProgramInfoLog(program, sizeof(infoLog), nullptr, infoLog);
        std::cerr << "Program linking failed: " << infoLog << std::endl;
        glDeleteProgram(program);
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        return 0;
    }

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return program;
}

static void setupVertexAttributes()
{
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, color)));
}

static void pushFace(std::vector<Vertex>& vertices, std::vector<unsigned int>& indices,
                     const glm::vec3& p0, const glm::vec3& p1,
                     const glm::vec3& p2, const glm::vec3& p3,
                     const glm::vec3& normal, const glm::vec3& color)
{
    const unsigned int base = static_cast<unsigned int>(vertices.size());
    vertices.push_back(Vertex{ p0, normal, color });
    vertices.push_back(Vertex{ p1, normal, color });
    vertices.push_back(Vertex{ p2, normal, color });
    vertices.push_back(Vertex{ p3, normal, color });

    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

static GLuint createCubeVAO(GLuint& vbo, GLuint& ebo, GLsizei& indexCount)
{
    const float s = 0.5f;

    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;

    pushFace(vertices, indices,
             glm::vec3(-s, -s,  s), glm::vec3( s, -s,  s), glm::vec3( s,  s,  s), glm::vec3(-s,  s,  s),
             glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.90f, 0.20f, 0.20f));
    pushFace(vertices, indices,
             glm::vec3( s, -s, -s), glm::vec3(-s, -s, -s), glm::vec3(-s,  s, -s), glm::vec3( s,  s, -s),
             glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.90f, 0.60f, 0.20f));
    pushFace(vertices, indices,
             glm::vec3( s, -s,  s), glm::vec3( s, -s, -s), glm::vec3( s,  s, -s), glm::vec3( s,  s,  s),
             glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.20f, 0.90f, 0.30f));
    pushFace(vertices, indices,
             glm::vec3(-s, -s, -s), glm::vec3(-s, -s,  s), glm::vec3(-s,  s,  s), glm::vec3(-s,  s, -s),
             glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.20f, 0.40f, 0.90f));
    pushFace(vertices, indices,
             glm::vec3(-s,  s,  s), glm::vec3( s,  s,  s), glm::vec3( s,  s, -s), glm::vec3(-s,  s, -s),
             glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.90f, 0.90f, 0.20f));
    pushFace(vertices, indices,
             glm::vec3(-s, -s, -s), glm::vec3( s, -s, -s), glm::vec3( s, -s,  s), glm::vec3(-s, -s,  s),
             glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.80f, 0.30f, 0.90f));

    indexCount = static_cast<GLsizei>(indices.size());

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                 vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(), GL_STATIC_DRAW);

    setupVertexAttributes();

    glBindVertexArray(0);
    return vao;
}

static GLuint createCylinderVAO(GLuint& vbo, GLuint& ebo, GLsizei& indexCount)
{
    constexpr int kSegments = 32;
    constexpr float kRadius = 0.5f;
    constexpr float kHalfHeight = 0.5f;
    const glm::vec3 grey(0.25f, 0.25f, 0.28f);
    const float twoPi = 2.0f * 3.14159265f;

    std::vector<Vertex> vertices;
    std::vector<unsigned int> indices;

    for (int i = 0; i < kSegments; ++i)
    {
        const float a0 = static_cast<float>(i) / kSegments * twoPi;
        const float a1 = static_cast<float>(i + 1) / kSegments * twoPi;
        const float c0 = std::cos(a0);
        const float s0 = std::sin(a0);
        const float c1 = std::cos(a1);
        const float s1 = std::sin(a1);

        const glm::vec3 n0(c0, 0.0f, s0);
        const glm::vec3 n1(c1, 0.0f, s1);

        const unsigned int base = static_cast<unsigned int>(vertices.size());
        vertices.push_back(Vertex{ glm::vec3(kRadius * c0, -kHalfHeight, kRadius * s0), n0, grey });
        vertices.push_back(Vertex{ glm::vec3(kRadius * c1, -kHalfHeight, kRadius * s1), n1, grey });
        vertices.push_back(Vertex{ glm::vec3(kRadius * c1,  kHalfHeight, kRadius * s1), n1, grey });
        vertices.push_back(Vertex{ glm::vec3(kRadius * c0,  kHalfHeight, kRadius * s0), n0, grey });

        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 0);
        indices.push_back(base + 2);
        indices.push_back(base + 3);
    }

    {
        const unsigned int center = static_cast<unsigned int>(vertices.size());
        vertices.push_back(Vertex{ glm::vec3(0.0f, kHalfHeight, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), grey });
        for (int i = 0; i < kSegments; ++i)
        {
            const float a0 = static_cast<float>(i) / kSegments * twoPi;
            const float a1 = static_cast<float>(i + 1) / kSegments * twoPi;
            vertices.push_back(Vertex{ glm::vec3(kRadius * std::cos(a0), kHalfHeight, kRadius * std::sin(a0)),
                                       glm::vec3(0.0f, 1.0f, 0.0f), grey });
            vertices.push_back(Vertex{ glm::vec3(kRadius * std::cos(a1), kHalfHeight, kRadius * std::sin(a1)),
                                       glm::vec3(0.0f, 1.0f, 0.0f), grey });
            const unsigned int v0 = center + 1 + 2 * i;
            const unsigned int v1 = center + 2 + 2 * i;
            indices.push_back(center);
            indices.push_back(v0);
            indices.push_back(v1);
        }
    }

    {
        const unsigned int center = static_cast<unsigned int>(vertices.size());
        vertices.push_back(Vertex{ glm::vec3(0.0f, -kHalfHeight, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), grey });
        for (int i = 0; i < kSegments; ++i)
        {
            const float a0 = static_cast<float>(i) / kSegments * twoPi;
            const float a1 = static_cast<float>(i + 1) / kSegments * twoPi;
            vertices.push_back(Vertex{ glm::vec3(kRadius * std::cos(a1), -kHalfHeight, kRadius * std::sin(a1)),
                                       glm::vec3(0.0f, -1.0f, 0.0f), grey });
            vertices.push_back(Vertex{ glm::vec3(kRadius * std::cos(a0), -kHalfHeight, kRadius * std::sin(a0)),
                                       glm::vec3(0.0f, -1.0f, 0.0f), grey });
            const unsigned int v0 = center + 1 + 2 * i;
            const unsigned int v1 = center + 2 + 2 * i;
            indices.push_back(center);
            indices.push_back(v0);
            indices.push_back(v1);
        }
    }

    indexCount = static_cast<GLsizei>(indices.size());

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                 vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(), GL_STATIC_DRAW);

    setupVertexAttributes();

    glBindVertexArray(0);
    return vao;
}

static GLuint createGridVAO(GLuint& vbo, GLsizei& lineCount)
{
    const int half = 28;
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 gridColor(0.20f, 0.22f, 0.26f);

    std::vector<Vertex> vertices;
    for (int i = -half; i <= half; ++i)
    {
        vertices.push_back(Vertex{ glm::vec3(-half, 0.0f, static_cast<float>(i)), up, gridColor });
        vertices.push_back(Vertex{ glm::vec3( half, 0.0f, static_cast<float>(i)), up, gridColor });
        vertices.push_back(Vertex{ glm::vec3(static_cast<float>(i), 0.0f, -half), up, gridColor });
        vertices.push_back(Vertex{ glm::vec3(static_cast<float>(i), 0.0f,  half), up, gridColor });
    }
    lineCount = static_cast<GLsizei>(vertices.size());

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                 vertices.data(), GL_STATIC_DRAW);

    setupVertexAttributes();

    glBindVertexArray(0);
    return vao;
}

static GLuint createGroundVAO(GLuint& vbo, GLuint& ebo, GLsizei& indexCount)
{
    const float half = 120.0f;
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::vec3 grass(0.11f, 0.24f, 0.11f);

    const std::vector<Vertex> vertices = {
        Vertex{ glm::vec3(-half, -0.05f, -half), up, grass },
        Vertex{ glm::vec3( half, -0.05f, -half), up, grass },
        Vertex{ glm::vec3( half, -0.05f,  half), up, grass },
        Vertex{ glm::vec3(-half, -0.05f,  half), up, grass },
    };
    const std::vector<unsigned int> indices = { 0, 1, 2, 0, 2, 3 };
    indexCount = static_cast<GLsizei>(indices.size());

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &ebo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                 vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)),
                 indices.data(), GL_STATIC_DRAW);

    setupVertexAttributes();

    glBindVertexArray(0);
    return vao;
}

static std::vector<TrackWall> buildTrack()
{
    std::vector<TrackWall> walls;
    const float twoPi = 2.0f * 3.14159265f;
    const float offset = kTrackRoadWidth * 0.5f + kWallWidth * 0.5f;
    const glm::vec3 wallColor(0.30f, 0.31f, 0.35f);

    for (int i = 0; i < kWallSegments; ++i)
    {
        const float t = static_cast<float>(i) / kWallSegments * twoPi;
        const float x = kTrackMajor * std::cos(t);
        const float z = kTrackMinor * std::sin(t);

        const float tangentX = -kTrackMajor * std::sin(t);
        const float tangentZ = kTrackMinor * std::cos(t);
        const float tangentLen = std::sqrt(tangentX * tangentX + tangentZ * tangentZ);
        const float tx = tangentX / tangentLen;
        const float tz = tangentZ / tangentLen;
        const float yaw = std::atan2(tx, tz);

        const float radialX = x / kTrackMajor;
        const float radialZ = z / kTrackMinor;
        const float radialLen = std::sqrt(radialX * radialX + radialZ * radialZ);

        for (int side = 0; side < 2; ++side)
        {
            const float sign = side == 0 ? 1.0f : -1.0f;
            glm::mat4 model = glm::mat4(1.0f);
            model = glm::translate(model, glm::vec3(x + radialX / radialLen * sign * offset,
                                                    kWallHeight * 0.5f,
                                                    z + radialZ / radialLen * sign * offset));
            model = glm::rotate(model, yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, glm::vec3(kWallWidth, kWallHeight, kWallLength));
            walls.push_back(TrackWall{ model, wallColor });
        }
    }
    return walls;
}

static void randomizeObstacle(Obstacle& obstacle)
{
    static std::uniform_real_distribution<float> angleDist(0.0f, 6.2831853f);
    static std::uniform_real_distribution<float> ringDist(0.55f, 0.92f);
    static std::uniform_int_distribution<int> colorDist(0, 4);
    static const glm::vec3 palette[5] = {
        glm::vec3(0.90f, 0.25f, 0.25f),
        glm::vec3(0.20f, 0.85f, 0.25f),
        glm::vec3(0.25f, 0.45f, 0.90f),
        glm::vec3(0.90f, 0.80f, 0.20f),
        glm::vec3(0.90f, 0.40f, 0.80f),
    };

    const float a = angleDist(g_rng);
    const float r = ringDist(g_rng);
    obstacle.position = glm::vec3(kTrackMajor * r * std::cos(a), 0.5f, kTrackMinor * r * std::sin(a));
    const int ci = colorDist(g_rng);
    obstacle.color = palette[ci];
    obstacle.isGreen = (ci == 1);
    obstacle.active = true;
    obstacle.respawnTimer = 0.0f;
}

static std::vector<Obstacle> createObstacles()
{
    std::vector<Obstacle> obstacles(kObstacleCount);
    const glm::vec2 startPos(kTrackMajor - 1.5f, 0.0f);

    for (Obstacle& obstacle : obstacles)
    {
        randomizeObstacle(obstacle);
        int attempts = 0;
        glm::vec2 oPos(obstacle.position.x, obstacle.position.z);
        while (glm::length(oPos - startPos) < 5.0f && attempts < 20)
        {
            randomizeObstacle(obstacle);
            oPos = glm::vec2(obstacle.position.x, obstacle.position.z);
            ++attempts;
        }
    }
    return obstacles;
}

static void framebufferSizeCallback(GLFWwindow* window, int width, int height)
{
    glViewport(0, 0, width, height);
}

static void cursorPosCallback(GLFWwindow* window, double xpos, double ypos)
{
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) != GLFW_PRESS)
    {
        g_firstMouse = true;
        return;
    }

    if (g_firstMouse)
    {
        g_lastMouseX = xpos;
        g_lastMouseY = ypos;
        g_firstMouse = false;
    }

    const double xOffset = xpos - g_lastMouseX;
    const double yOffset = g_lastMouseY - ypos;
    g_lastMouseX = xpos;
    g_lastMouseY = ypos;

    const float sensitivity = 0.15f;
    g_camera.orbit(static_cast<float>(xOffset) * sensitivity,
                   static_cast<float>(yOffset) * sensitivity);
}

int main()
{
    if (!glfwInit())
    {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return -1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "F1 Racer", nullptr, nullptr);
    if (window == nullptr)
    {
        std::cerr << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
    glfwSetCursorPosCallback(window, cursorPosCallback);

    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)))
    {
        std::cerr << "Failed to initialize GLAD" << std::endl;
        glfwTerminate();
        return -1;
    }

    std::cout << "OpenGL version: " << glGetString(GL_VERSION) << std::endl;
    std::cout << "Controls: WASD drive | A/D steer | L headlight | left-drag mouse to orbit" << std::endl;

    glEnable(GL_DEPTH_TEST);

    GLuint shaderProgram = createShaderProgram();
    GLint modelLoc = glGetUniformLocation(shaderProgram, "uModel");
    GLint viewLoc = glGetUniformLocation(shaderProgram, "uView");
    GLint projLoc = glGetUniformLocation(shaderProgram, "uProjection");
    GLint lightDirLoc = glGetUniformLocation(shaderProgram, "uLightDir");
    GLint camPosLoc = glGetUniformLocation(shaderProgram, "uCamPos");
    GLint overrideColorLoc = glGetUniformLocation(shaderProgram, "uOverrideColor");
    GLint colorOverrideLoc = glGetUniformLocation(shaderProgram, "uColorOverride");
    GLint lightColorLoc = glGetUniformLocation(shaderProgram, "uLightColor");
    GLint spotPosLoc = glGetUniformLocation(shaderProgram, "uSpotPos");
    GLint spotDirLoc = glGetUniformLocation(shaderProgram, "uSpotDir");
    GLint spotColorLoc = glGetUniformLocation(shaderProgram, "uSpotColor");
    GLint spotInnerLoc = glGetUniformLocation(shaderProgram, "uSpotInnerCutoff");
    GLint spotOuterLoc = glGetUniformLocation(shaderProgram, "uSpotOuterCutoff");
    GLint spotOnLoc = glGetUniformLocation(shaderProgram, "uSpotOn");
    GLint shininessLoc = glGetUniformLocation(shaderProgram, "uShininess");

    GLuint cubeVbo = 0;
    GLuint cubeEbo = 0;
    GLsizei cubeIndexCount = 0;
    GLuint cubeVao = createCubeVAO(cubeVbo, cubeEbo, cubeIndexCount);

    GLuint wheelVbo = 0;
    GLuint wheelEbo = 0;
    GLsizei wheelIndexCount = 0;
    GLuint wheelVao = createCylinderVAO(wheelVbo, wheelEbo, wheelIndexCount);

    GLuint gridVbo = 0;
    GLsizei gridLineCount = 0;
    GLuint gridVao = createGridVAO(gridVbo, gridLineCount);

    GLuint groundVbo = 0;
    GLuint groundEbo = 0;
    GLsizei groundIndexCount = 0;
    GLuint groundVao = createGroundVAO(groundVbo, groundEbo, groundIndexCount);

    const std::vector<TrackWall> trackWalls = buildTrack();
    std::vector<Obstacle> obstacles = createObstacles();

    Car car;
    const glm::vec3 lightDir = glm::normalize(glm::vec3(-0.5f, 1.0f, -0.5f));

    const float halfPi = 3.14159265f * 0.5f;

    const glm::vec3 frontLeft(kWheelX, kWheelY, kAxleZ);
    const glm::vec3 frontRight(-kWheelX, kWheelY, kAxleZ);
    const glm::vec3 rearLeft(kWheelX, kWheelY, -kAxleZ);
    const glm::vec3 rearRight(-kWheelX, kWheelY, -kAxleZ);

    const float carRadius = kBodyLength * 0.25f;
    const float obstacleRadius = kObstacleSize * 0.7f;

    float lastFrame = 0.0f;

    while (!glfwWindowShouldClose(window))
    {
        const float currentFrame = static_cast<float>(glfwGetTime());
        const float deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        glfwPollEvents();

        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }

        const glm::vec3 forward(std::sin(glm::radians(car.yaw)), 0.0f, std::cos(glm::radians(car.yaw)));

        if (car.boostTime > 0.0f)
        {
            car.boostTime = std::max(0.0f, car.boostTime - deltaTime);
        }

        const float effectiveSpeed = car.speed * (car.boostTime > 0.0f ? 2.0f : 1.0f);

        float forwardSpeed = 0.0f;
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        {
            car.position += forward * effectiveSpeed * deltaTime;
            forwardSpeed = effectiveSpeed;
        }
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        {
            car.position -= forward * effectiveSpeed * deltaTime;
            forwardSpeed = -effectiveSpeed;
        }

        car.wheelSpin += (forwardSpeed / kWheelRadius) * deltaTime;

        float steerTarget = 0.0f;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        {
            car.yaw += car.turnSpeed * deltaTime;
            steerTarget = kMaxSteer;
        }
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        {
            car.yaw -= car.turnSpeed * deltaTime;
            steerTarget = -kMaxSteer;
        }

        car.steerAngle += (steerTarget - car.steerAngle) * std::min(1.0f, 8.0f * deltaTime);

        if (glfwGetKey(window, GLFW_KEY_L) == GLFW_PRESS && !g_lWasPressed)
        {
            g_headlightOn = !g_headlightOn;
            g_lWasPressed = true;
            std::cout << "Headlight: " << (g_headlightOn ? "ON" : "OFF") << std::endl;
        }
        if (glfwGetKey(window, GLFW_KEY_L) == GLFW_RELEASE)
        {
            g_lWasPressed = false;
        }

        for (Obstacle& obstacle : obstacles)
        {
            if (!obstacle.active)
            {
                obstacle.respawnTimer -= deltaTime;
                if (obstacle.respawnTimer <= 0.0f)
                {
                    randomizeObstacle(obstacle);
                    obstacle.active = true;
                }
                continue;
            }

            const float dx = car.position.x - obstacle.position.x;
            const float dz = car.position.z - obstacle.position.z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            const float hitRange = carRadius + obstacleRadius;

            if (dist < hitRange)
            {
                if (obstacle.isGreen)
                {
                    car.boostTime = kBoostDuration;
                    obstacle.active = false;
                    obstacle.respawnTimer = kBoostRespawn;
                    std::cout << "SPEED BOOST!" << std::endl;
                }
                else if (dist > 0.0001f)
                {
                    const float push = hitRange - dist;
                    car.position.x += dx / dist * push;
                    car.position.z += dz / dist * push;
                }
            }
        }

        g_camera.chaseUpdate(car.position, forward, deltaTime);

        int fbWidth = 0;
        int fbHeight = 0;
        glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
        const float aspect = fbHeight > 0 ? static_cast<float>(fbWidth) / static_cast<float>(fbHeight) : 1.0f;
        const glm::mat4 projection = glm::perspective(glm::radians(45.0f), aspect, 0.1f, 100.0f);
        const glm::mat4 view = g_camera.getViewMatrix();

        glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glUseProgram(shaderProgram);
        glUniformMatrix4fv(viewLoc, 1, GL_FALSE, &view[0][0]);
        glUniformMatrix4fv(projLoc, 1, GL_FALSE, &projection[0][0]);
        glUniform3f(lightDirLoc, lightDir.x, lightDir.y, lightDir.z);
        const glm::vec3 camPos = g_camera.getPosition();
        glUniform3f(camPosLoc, camPos.x, camPos.y, camPos.z);
        glUniform3f(lightColorLoc, 1.0f, 1.0f, 1.0f);

        glm::mat4 carModel = glm::mat4(1.0f);
        carModel = glm::translate(carModel, car.position);
        carModel = glm::rotate(carModel, glm::radians(car.yaw), glm::vec3(0.0f, 1.0f, 0.0f));

        const float headlightHeight = 0.7f;
        const float headlightFront = kBodyLength * 0.5f + 0.3f;
        const glm::vec3 headlightLocal(0.0f, headlightHeight, headlightFront);
        const glm::vec3 headlightPos = carModel * glm::vec4(headlightLocal, 1.0f);
        const glm::vec3 headlightDir = glm::normalize(carModel * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));

        glUniform3f(spotPosLoc, headlightPos.x, headlightPos.y, headlightPos.z);
        glUniform3f(spotDirLoc, headlightDir.x, headlightDir.y, headlightDir.z);
        glUniform3f(spotColorLoc, 1.0f, 1.0f, 0.9f);
        glUniform1f(spotInnerLoc, std::cos(glm::radians(12.0f)));
        glUniform1f(spotOuterLoc, std::cos(glm::radians(18.0f)));
        glUniform1i(spotOnLoc, g_headlightOn ? 1 : 0);

        glUniform1i(overrideColorLoc, 0);
        glUniform3f(colorOverrideLoc, 1.0f, 1.0f, 1.0f);

        glm::mat4 model = glm::mat4(1.0f);
        glUniform1f(shininessLoc, 4.0f);
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &model[0][0]);
        glBindVertexArray(groundVao);
        glDrawElements(GL_TRIANGLES, groundIndexCount, GL_UNSIGNED_INT, nullptr);

        glUniform1f(shininessLoc, 8.0f);
        glBindVertexArray(gridVao);
        glDrawArrays(GL_LINES, 0, gridLineCount);

        for (const TrackWall& wall : trackWalls)
        {
            glUniform1i(overrideColorLoc, 1);
            glUniform3f(colorOverrideLoc, wall.color.x, wall.color.y, wall.color.z);
            glUniform1f(shininessLoc, 8.0f);
            glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &wall.model[0][0]);
            glBindVertexArray(cubeVao);
            glDrawElements(GL_TRIANGLES, cubeIndexCount, GL_UNSIGNED_INT, nullptr);
        }

        for (const Obstacle& obstacle : obstacles)
        {
            if (!obstacle.active)
            {
                continue;
            }

            model = glm::mat4(1.0f);
            model = glm::translate(model, obstacle.position);
            model = glm::scale(model, glm::vec3(kObstacleSize));
            glUniform1i(overrideColorLoc, 1);
            glUniform3f(colorOverrideLoc, obstacle.color.x, obstacle.color.y, obstacle.color.z);
            glUniform1f(shininessLoc, 16.0f);
            glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &model[0][0]);
            glBindVertexArray(cubeVao);
            glDrawElements(GL_TRIANGLES, cubeIndexCount, GL_UNSIGNED_INT, nullptr);
        }

        glUniform1i(overrideColorLoc, 0);

        const glm::vec3 bodyColor = car.boostTime > 0.0f
            ? glm::vec3(0.95f, 0.55f, 0.15f)
            : glm::vec3(0.85f, 0.08f, 0.08f);

        MatrixStack stack;
        stack.push(carModel);

        stack.push(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, kBodyY, 0.0f)) *
                   glm::scale(glm::mat4(1.0f), glm::vec3(kBodyWidth, kBodyHeight, kBodyLength)));
        glUniform1i(overrideColorLoc, 1);
        glUniform3f(colorOverrideLoc, bodyColor.x, bodyColor.y, bodyColor.z);
        glUniform1f(shininessLoc, 32.0f);
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &stack.top()[0][0]);
        glBindVertexArray(cubeVao);
        glDrawElements(GL_TRIANGLES, cubeIndexCount, GL_UNSIGNED_INT, nullptr);
        stack.pop();

        glUniform1i(overrideColorLoc, 0);
        glUniform3f(colorOverrideLoc, 1.0f, 1.0f, 1.0f);
        glUniform1f(shininessLoc, 16.0f);

        const glm::vec3 wheelPositions[4] = { frontLeft, frontRight, rearLeft, rearRight };

        for (int i = 0; i < 4; ++i)
        {
            const bool isFront = i < 2;
            const float steer = isFront ? car.steerAngle : 0.0f;

            stack.push(glm::translate(glm::mat4(1.0f), wheelPositions[i]));
            stack.push(glm::rotate(glm::mat4(1.0f), glm::radians(steer), glm::vec3(0.0f, 1.0f, 0.0f)));
            stack.push(glm::rotate(glm::mat4(1.0f), car.wheelSpin, glm::vec3(1.0f, 0.0f, 0.0f)) *
                       glm::rotate(glm::mat4(1.0f), halfPi, glm::vec3(0.0f, 0.0f, 1.0f)) *
                       glm::scale(glm::mat4(1.0f), glm::vec3(kWheelRadius, kWheelWidth, kWheelRadius)));

            glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &stack.top()[0][0]);
            glBindVertexArray(wheelVao);
            glDrawElements(GL_TRIANGLES, wheelIndexCount, GL_UNSIGNED_INT, nullptr);

            stack.pop();
            stack.pop();
            stack.pop();
        }

        stack.pop();

        glfwSwapBuffers(window);
    }

    glDeleteVertexArrays(1, &cubeVao);
    glDeleteBuffers(1, &cubeVbo);
    glDeleteBuffers(1, &cubeEbo);
    glDeleteVertexArrays(1, &wheelVao);
    glDeleteBuffers(1, &wheelVbo);
    glDeleteBuffers(1, &wheelEbo);
    glDeleteVertexArrays(1, &gridVao);
    glDeleteBuffers(1, &gridVbo);
    glDeleteVertexArrays(1, &groundVao);
    glDeleteBuffers(1, &groundVbo);
    glDeleteBuffers(1, &groundEbo);
    glDeleteProgram(shaderProgram);

    glfwTerminate();
    return 0;
}
