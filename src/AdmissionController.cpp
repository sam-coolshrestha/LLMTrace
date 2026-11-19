#include "AdmissionController.hpp"

double estimateTaskMemoryMB(const Task& task)
{
    // Estimated fixed overhead for a task
    const double BASE_MEMORY_MB = 50.0;

    // Estimated memory cost per generated token (heuristic)
    const double MEMORY_PER_TOKEN_MB = 0.05;

    double estimatedMemory =
        BASE_MEMORY_MB +
        (task.maxTokens * MEMORY_PER_TOKEN_MB);

    return estimatedMemory;
}
