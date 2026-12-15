#include "PriorityScheduler.hpp"

#include <algorithm>
#include <iostream>

using namespace std;

vector<Task> generatePrioritySchedule(
    const vector<Task>& tasks
)
{
    // Create a copy so the original workload remains unchanged
    vector<Task> priorityTasks = tasks;

    // Sort by priority.
    // Smaller priority number means higher priority.
    // If priorities are equal, earlier arrival time comes first.
    stable_sort(
        priorityTasks.begin(),
        priorityTasks.end(),
        [](const Task& a, const Task& b)
        {
            if (a.priority != b.priority)
            {
                return a.priority < b.priority;
            }

            return a.arrivalTime < b.arrivalTime;
        }
    );

    cout << "\n========== PRIORITY SCHEDULING ==========\n";
    cout << "Lower number = Higher priority\n\n";

    for (const Task& task : priorityTasks)
    {
        cout << "Task " << task.id
             << " | Priority: " << task.priority
             << " | Arrival Time: " << task.arrivalTime
             << "\n";
    }

    cout << "======================================= \n";

    return priorityTasks;
}
