#ifndef TASK_HPP
#define TASK_HPP

#include <string>

struct Task {
    int id;
    std::string type;
    std::string prompt;
    int priority;
    int maxTokens;
    double arrivalTime;
};

#endif
