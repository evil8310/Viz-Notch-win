#pragma once
#include <cmath>

struct Spring {
    float value = 0.0f;
    float target = 0.0f;
    float velocity = 0.0f;

    float stiffness = 420.0f; // Higher = snappier response
    float damping = 32.0f;    // Critical damping ≈ 2 * sqrt(stiffness)

    void snap(float v) {
        value = target = v;
        velocity = 0.0f;
    }

    // Sub-stepped integration for stability at any refresh rate
    bool update(float dt) {
        if (isSettled()) {
            value = target;
            velocity = 0.0f;
            return false;
        }

        constexpr float maxStep = 1.0f / 240.0f;
        float remaining = dt;
        while (remaining > 0.0f) {
            float step = (remaining < maxStep) ? remaining : maxStep;
            float force = -stiffness * (value - target);
            float dampForce = -damping * velocity;
            velocity += (force + dampForce) * step;
            value += velocity * step;
            remaining -= step;
        }

        if (isSettled()) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }

    bool isSettled() const {
        return std::fabs(value - target) < 0.05f && std::fabs(velocity) < 0.5f;
    }
};