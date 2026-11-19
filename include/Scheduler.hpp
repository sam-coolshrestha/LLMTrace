#ifndef SCHEDULER_HPP
#define SCHEDULER_HPP

#include <vector>
#include "Task.hpp"

struct RRSlice
{
    int taskId;
    int sliceNumber;
    int tokensAllocated;
    int remainingTokens;
};

std::vector<RRSlice> generateRoundRobin(
    const std::vector<Task>& tasks,
    int quantum
);

#endif
