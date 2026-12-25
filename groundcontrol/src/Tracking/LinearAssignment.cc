#include "LinearAssignment.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace LinearAssignment {

std::vector<int> maximize(const std::vector<double>& scores, int rowCount, int columnCount)
{
    std::vector<int> result(static_cast<size_t>(std::max(rowCount, 0)), -1);
    if (rowCount <= 0 || columnCount <= 0 ||
        scores.size() != static_cast<size_t>(rowCount) * static_cast<size_t>(columnCount)) {
        return result;
    }

    // The algorithm needs at least as many workers as jobs, so the smaller dimension is assigned to the larger one.
    const bool transposed = rowCount > columnCount;
    const size_t jobCount = static_cast<size_t>(std::min(rowCount, columnCount));
    const size_t workerCount = static_cast<size_t>(std::max(rowCount, columnCount));
    const auto score = [&](size_t job, size_t worker) {
        const size_t row = transposed ? worker : job;
        const size_t column = transposed ? job : worker;
        return scores[row * static_cast<size_t>(columnCount) + column];
    };

    // Shortest augmenting paths with potentials, minimizing the negative score. Index 0 is a sentinel.
    constexpr double kInfinity = std::numeric_limits<double>::infinity();
    std::vector<double> jobPotential(jobCount + 1, 0.0);
    std::vector<double> workerPotential(workerCount + 1, 0.0);
    std::vector<size_t> jobOfWorker(workerCount + 1, 0);
    std::vector<size_t> previousWorker(workerCount + 1, 0);
    for (size_t job = 1; job <= jobCount; ++job) {
        std::vector<double> distance(workerCount + 1, kInfinity);
        std::vector<bool> visited(workerCount + 1, false);
        jobOfWorker[0] = job;
        size_t current = 0;
        do {
            visited[current] = true;
            const size_t currentJob = jobOfWorker[current];
            double smallestStep = kInfinity;
            size_t next = 0;
            for (size_t worker = 1; worker <= workerCount; ++worker) {
                if (visited[worker]) {
                    continue;
                }
                const double cost =
                    -score(currentJob - 1, worker - 1) - jobPotential[currentJob] - workerPotential[worker];
                if (cost < distance[worker]) {
                    distance[worker] = cost;
                    previousWorker[worker] = current;
                }
                if (distance[worker] < smallestStep) {
                    smallestStep = distance[worker];
                    next = worker;
                }
            }
            if (next == 0) {
                return result;  // Only possible if a score is not a finite number
            }
            for (size_t worker = 0; worker <= workerCount; ++worker) {
                if (visited[worker]) {
                    jobPotential[jobOfWorker[worker]] += smallestStep;
                    workerPotential[worker] -= smallestStep;
                } else {
                    distance[worker] -= smallestStep;
                }
            }
            current = next;
        } while (jobOfWorker[current] != 0);
        while (current != 0) {
            jobOfWorker[current] = jobOfWorker[previousWorker[current]];
            current = previousWorker[current];
        }
    }

    for (size_t worker = 1; worker <= workerCount; ++worker) {
        const size_t job = jobOfWorker[worker];
        if (job != 0 && score(job - 1, worker - 1) > 0.0) {
            const size_t row = transposed ? worker : job;
            const size_t column = transposed ? job : worker;
            result[row - 1] = static_cast<int>(column) - 1;
        }
    }
    return result;
}

}  // namespace LinearAssignment
