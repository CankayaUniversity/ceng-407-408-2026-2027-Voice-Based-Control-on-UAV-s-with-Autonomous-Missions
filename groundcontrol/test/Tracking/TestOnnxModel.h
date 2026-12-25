#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>

/// \brief Tiny ONNX models, so that tests do not need a binary file.
namespace TestOnnxModel {

using Shape = QList<qint64>;

inline constexpr int kFloatType = 1;  // onnx.TensorProto.FLOAT

/// A model whose output is its input with a different shape, so results are easy to predict.
QByteArray reshapeModel(const Shape& inputShape, const Shape& outputShape, int elementType = kFloatType);

/// 3 x 4 x 8 input values become 2 classes at 16 anchors.
QByteArray validModel();

}  // namespace TestOnnxModel
