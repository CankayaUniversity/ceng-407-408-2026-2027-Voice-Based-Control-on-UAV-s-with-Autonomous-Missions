#include "TestOnnxModel.h"

namespace {

constexpr int kInt64Type = 7;  // onnx.TensorProto.INT64

using TestOnnxModel::Shape;

// Minimal protobuf writer, just enough to describe a one-node ONNX model without shipping a binary file.
QByteArray varint(quint64 value)
{
    QByteArray bytes;
    do {
        bytes.append(static_cast<char>((value & 0x7F) | (value > 0x7F ? 0x80 : 0)));
        value >>= 7;
    } while (value != 0);
    return bytes;
}

QByteArray numberField(int field, qint64 value)
{
    return varint(static_cast<quint64>(field) << 3) + varint(static_cast<quint64>(value));
}

QByteArray bytesField(int field, const QByteArray& value)
{
    return varint((static_cast<quint64>(field) << 3) | 2) + varint(static_cast<quint64>(value.size())) + value;
}

QByteArray valueInfo(const QByteArray& name, int elementType, const Shape& shape)
{
    QByteArray dimensions;
    for (const qint64 dimension : shape) {
        dimensions += bytesField(1, dimension < 0 ? bytesField(2, "dynamic") : numberField(1, dimension));
    }
    const QByteArray tensorType = numberField(1, elementType) + bytesField(2, dimensions);
    return bytesField(1, name) + bytesField(2, bytesField(1, tensorType));
}

}  // namespace

namespace TestOnnxModel {

QByteArray reshapeModel(const Shape& inputShape, const Shape& outputShape, int elementType)
{
    QByteArray targetShape = numberField(1, outputShape.size()) + numberField(2, kInt64Type);
    for (const qint64 dimension : outputShape) {
        targetShape += numberField(7, dimension);
    }
    targetShape += bytesField(8, "shape");

    const QByteArray node =
        bytesField(1, "images") + bytesField(1, "shape") + bytesField(2, "output") + bytesField(4, "Reshape");
    const QByteArray graph = bytesField(1, node) + bytesField(2, "test") + bytesField(5, targetShape) +
                             bytesField(11, valueInfo("images", elementType, inputShape)) +
                             bytesField(12, valueInfo("output", elementType, outputShape));
    return numberField(1, 8) + bytesField(7, graph) + bytesField(8, numberField(2, 17));
}

QByteArray validModel()
{
    return reshapeModel({1, 3, 4, 8}, {1, 6, 16});
}

}  // namespace TestOnnxModel
