#ifndef ADMISSION_CONTROLLER_HPP
#define ADMISSION_CONTROLLER_HPP

#include "Task.hpp"
#include <string>


enum class AdmissionDecision
{
    ADMIT,
    DEFER,
    REJECT
};


struct AdmissionResult
{
    AdmissionDecision decision;
    double availableRAM;
    double estimatedTaskRAM;
    double safetyReserve;
    std::string reason;
};

double estimateTaskMemoryMB(const Task& task);



// Check whether a task can be admitted
AdmissionResult checkAdmission(
    const Task& task,
    double safetyReserveMB = 1024.0,
    double maxTaskMemoryMB = 2000.0
);

// Convert the decision into printable text
std::string decisionToString(AdmissionDecision decision);

#endif
