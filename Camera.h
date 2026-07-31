#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

class OrbitCamera
{
public:
    OrbitCamera() = default;

    void setDistance(float distance)
    {
        m_distance = distance;
    }

    void setHeight(float height)
    {
        m_height = height;
    }

    void orbit(float deltaYaw, float deltaPitch)
    {
        m_mouseYawOffset += deltaYaw;
        m_mousePitchOffset = glm::clamp(m_mousePitchOffset + deltaPitch, -30.0f, 60.0f);
    }

    void resetMouseOffset()
    {
        m_mouseYawOffset = 0.0f;
        m_mousePitchOffset = 12.0f;
    }

    void chaseUpdate(const glm::vec3& carPosition, const glm::vec3& carForward, float deltaTime)
    {
        const float carHeading = std::atan2(carForward.x, carForward.z);
        const float yaw = carHeading + glm::radians(180.0f) + m_mouseYawOffset;
        const float pitch = glm::radians(m_mousePitchOffset);

        const glm::vec3 offset(
            m_distance * std::cos(pitch) * std::sin(yaw),
            m_distance * std::sin(pitch),
            m_distance * std::cos(pitch) * std::cos(yaw));

        const glm::vec3 desiredPosition = carPosition + glm::vec3(0.0f, m_height, 0.0f) + offset;
        const glm::vec3 desiredTarget = carPosition + glm::vec3(0.0f, 1.0f, 0.0f);

        const float t = 1.0f - std::exp(-m_smoothSpeed * deltaTime);
        if (!m_initialized)
        {
            m_position = desiredPosition;
            m_target = desiredTarget;
            m_initialized = true;
        }
        else
        {
            m_position = glm::mix(m_position, desiredPosition, t);
            m_target = glm::mix(m_target, desiredTarget, t);
        }
    }

    glm::vec3 getPosition() const
    {
        return m_position;
    }

    glm::vec3 getTarget() const
    {
        return m_target;
    }

    glm::mat4 getViewMatrix() const
    {
        return glm::lookAt(m_position, m_target, glm::vec3(0.0f, 1.0f, 0.0f));
    }

private:
    float m_distance = 9.0f;
    float m_height = 3.5f;
    float m_smoothSpeed = 5.0f;
    float m_mouseYawOffset = 0.0f;
    float m_mousePitchOffset = 12.0f;
    bool m_initialized = false;
    glm::vec3 m_position = glm::vec3(0.0f);
    glm::vec3 m_target = glm::vec3(0.0f);
};
