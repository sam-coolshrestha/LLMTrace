#include "Comparison.hpp"

#include "Scheduler.hpp"
#include "PriorityScheduler.hpp"

#include <algorithm>
#include <queue>
#include <iostream>
#include <fstream>
#include <iomanip>

using namespace std;

struct TaskTiming
{
    int taskId;
    double startTime;
    double completionTime;
};

struct RRState
{
    Task task;
    int remainingTokens;
};

// Calculate metrics from task start and completion times
SchedulingMetrics calculateMetrics(
    const string& algorithm,
    const vector<Task>& tasks,
    const vector<TaskTiming>& timings
)
{
    SchedulingMetrics metrics;

    metrics.algorithm = algorithm;
    metrics.averageWaitingTime = 0;
    metrics.averageTurnaroundTime = 0;
    metrics.averageResponseTime = 0;
    metrics.totalTime = 0;

    for (const Task& task : tasks)
    {
        for (const TaskTiming& timing : timings)
        {
            if (task.id == timing.taskId)
            {
                double turnaround =
                    timing.completionTime - task.arrivalTime;

                double waiting =
                    turnaround - task.maxTokens;

                double response =
                    timing.startTime - task.arrivalTime;

                metrics.averageWaitingTime += waiting;
                metrics.averageTurnaroundTime += turnaround;
                metrics.averageResponseTime += response;

                if (timing.completionTime > metrics.totalTime)
                {
                    metrics.totalTime = timing.completionTime;
                }

                break;
            }
        }
    }

    if (!tasks.empty())
    {
        metrics.averageWaitingTime /= tasks.size();
        metrics.averageTurnaroundTime /= tasks.size();
        metrics.averageResponseTime /= tasks.size();
    }

    return metrics;
}


// FCFS Simulation
SchedulingMetrics simulateFCFS(
    const vector<Task>& tasks
)
{
    vector<Task> orderedTasks = tasks;

    stable_sort(
        orderedTasks.begin(),
        orderedTasks.end(),
        [](const Task& a, const Task& b)
        {
            return a.arrivalTime < b.arrivalTime;
        }
    );

    vector<TaskTiming> timings;

    double currentTime = 0;

    for (const Task& task : orderedTasks)
    {
        if (currentTime < task.arrivalTime)
        {
            currentTime = task.arrivalTime;
        }

        double startTime = currentTime;

        currentTime += task.maxTokens;

        timings.push_back({
            task.id,
            startTime,
            currentTime
        });
    }

    return calculateMetrics(
        "FCFS",
        tasks,
        timings
    );
}


// Round Robin Simulation
SchedulingMetrics simulateRR(
    const vector<Task>& tasks,
    int quantum
)
{
    queue<RRState> readyQueue;

    vector<TaskTiming> timings;

    double currentTime = 0;

    // Assumption: all tasks are ready at time 0
    for (const Task& task : tasks)
    {
        readyQueue.push({
            task,
            task.maxTokens
        });
    }

    // Track first response time for each task
    vector<bool> started(tasks.size(), false);
    vector<double> firstStart(tasks.size(), 0);

    while (!readyQueue.empty())
    {
        RRState current = readyQueue.front();
        readyQueue.pop();

        int allocated =
            min(quantum, current.remainingTokens);

        // Record first time the task receives CPU
        for (size_t i = 0; i < tasks.size(); i++)
        {
            if (tasks[i].id == current.task.id && !started[i])
            {
                started[i] = true;
                firstStart[i] = currentTime;
            }
        }

        currentTime += allocated;

        current.remainingTokens -= allocated;

        if (current.remainingTokens > 0)
        {
            readyQueue.push(current);
        }
        else
        {
            timings.push_back({
                current.task.id,
                firstStart[
                    distance(
                        tasks.begin(),
                        find_if(
                            tasks.begin(),
                            tasks.end(),
                            [&](const Task& t)
                            {
                                return t.id == current.task.id;
                            }
                        )
                    )
                ],
                currentTime
            });
        }
    }

    return calculateMetrics(
        "Round Robin",
        tasks,
        timings
    );
}


// Priority Scheduling Simulation
SchedulingMetrics simulatePriority(
    const vector<Task>& tasks
)
{
    vector<Task> orderedTasks =
        generatePrioritySchedule(tasks);

    vector<TaskTiming> timings;

    double currentTime = 0;

    for (const Task& task : orderedTasks)
    {
        if (currentTime < task.arrivalTime)
        {
            currentTime = task.arrivalTime;
        }

        double startTime = currentTime;

        currentTime += task.maxTokens;

        timings.push_back({
            task.id,
            startTime,
            currentTime
        });
    }

    return calculateMetrics(
        "Priority",
        tasks,
        timings
    );
}


// Main comparison function
void compareSchedulers(
    const vector<Task>& tasks
)
{
    const int quantum = 25;

    SchedulingMetrics fcfs =
        simulateFCFS(tasks);

    SchedulingMetrics rr =
        simulateRR(tasks, quantum);

    SchedulingMetrics priority =
        simulatePriority(tasks);

    vector<SchedulingMetrics> results = {
        fcfs,
        rr,
        priority
    };

    cout << "\n\n========== SCHEDULER COMPARISON ==========\n";

    cout << left
         << setw(18) << "Algorithm"
         << setw(18) << "Avg Waiting"
         << setw(18) << "Avg Turnaround"
         << setw(18) << "Avg Response"
         << setw(18) << "Total Time"
         << "\n";

    for (const auto& result : results)
    {
        cout << left
             << setw(18) << result.algorithm
             << setw(18) << fixed << setprecision(2)
                    << result.averageWaitingTime
             << setw(18)
                    << result.averageTurnaroundTime
             << setw(18)
                    << result.averageResponseTime
             << setw(18)
                    << result.totalTime
             << "\n";
    }

    cout << "=========================================\n";


    // Save results to CSV
    ofstream file(
        "logs/scheduler_comparison.csv",
        ios::trunc
    );

    if (file.is_open())
    {
        file << "Algorithm,Average_Waiting_Time,"
             << "Average_Turnaround_Time,"
             << "Average_Response_Time,"
             << "Total_Scheduling_Time\n";

        for (const auto& result : results)
        {
            file << result.algorithm << ","
                 << result.averageWaitingTime << ","
                 << result.averageTurnaroundTime << ","
                 << result.averageResponseTime << ","
                 << result.totalTime << "\n";
        }

        file.close();

        cout << "\nComparison saved to "
             << "logs/scheduler_comparison.csv\n";
    }
    else
    {
        cerr << "Failed to save comparison CSV.\n";
    }
}
