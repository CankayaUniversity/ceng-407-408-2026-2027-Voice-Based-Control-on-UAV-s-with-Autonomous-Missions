#pragma once

#include <vector>

/// \brief Optimal one-to-one assignment (Hungarian algorithm).
namespace LinearAssignment {

/// Finds the pairs of rows and columns with the largest total score.
/// scores is a row-major matrix of non-negative values, in which 0 marks pairs that are not allowed.
/// Returns the column assigned to each row, or -1. All rows stay unassigned if the matrix size does not match.
std::vector<int> maximize(const std::vector<double>& scores, int rowCount, int columnCount);

}  // namespace LinearAssignment
