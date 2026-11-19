#ifndef COMPARISON_HPP
#define COMPARISON_HPP

#include <vector>
#include <string>
#include "Task.hpp"

struct SchedulingMetrics
{
    std::string algorithm;
    double averageWaitingTime;
    double averageTurnaroundTime;
    double averageResponseTime;
    double totalTime;
};

void compareSchedulers(const std::vector<Task>& tasks);

#endif
