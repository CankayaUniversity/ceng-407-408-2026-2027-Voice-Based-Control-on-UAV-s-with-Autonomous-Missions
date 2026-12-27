#include "FramePreprocessorTest.h"

#include <QtTest/QTest>
#include <algorithm>
#include <cmath>

#include "FramePreprocessor.h"
#include "TestVideoFrame.h"

using PixelFormat = QVideoFrameFormat::PixelFormat;

namespace {

constexpr QSize kModelSize(640, 640);
constexpr float kPadding = 114.0f / 255.0f;
constexpr double kColorTolerance = 0.02;  // 8-bit YUV cannot represent RGB exactly

QVideoFrameFormat makeFormat(const QSize& size, PixelFormat pixelFormat,
                             QVideoFrameFormat::ColorSpace colorSpace = QVideoFrameFormat::ColorSpace_BT601,
                             QVideoFrameFormat::ColorRange colorRange = QVideoFrameFormat::ColorRange_Video)
{
    QVideoFrameFormat format(size, pixelFormat);
    format.setColorSpace(colorSpace);
    format.setColorRange(colorRange);
    return format;
}

/// Top-left red, top-right green, bottom-left blue, bottom-right white.
std::function<QColor(int, int)> quadrants(const QSize& size)
{
    return [size](int x, int y) {
        const bool right = x >= size.width() / 2;
        const bool bottom = y >= size.height() / 2;
        return bottom ? (right ? QColor(Qt::white) : QColor(Qt::blue)) : (right ? QColor(Qt::green) : QColor(Qt::red));
    };
}

QColor colorFromLetter(QChar letter)
{
    switch (letter.toLatin1()) {
        case 'R':
            return Qt::red;
        case 'G':
            return Qt::green;
        case 'B':
            return Qt::blue;
        default:
            return Qt::white;
    }
}

/// Width and height of the model input, which is square in all of these tests.
int modelLength(const FramePreprocessor& preprocessor)
{
    return qRound(std::sqrt(preprocessor.tensor().size() / 3.0));
}

std::array<float, 3> pixelAt(const FramePreprocessor& preprocessor, int x, int y)
{
    const size_t length = static_cast<size_t>(modelLength(preprocessor));
    const size_t planeSize = length * length;
    const size_t index = static_cast<size_t>(y) * length + x;
    const std::span<const float> tensor = preprocessor.tensor();
    return {tensor[index], tensor[planeSize + index], tensor[2 * planeSize + index]};
}

double difference(const std::array<float, 3>& pixel, const std::array<double, 3>& expected)
{
    return std::max(
        {std::abs(pixel[0] - expected[0]), std::abs(pixel[1] - expected[1]), std::abs(pixel[2] - expected[2])});
}

double difference(const std::array<float, 3>& pixel, const QColor& expected)
{
    return difference(pixel, std::array<double, 3>{expected.redF(), expected.greenF(), expected.blueF()});
}

/// Pixel at a relative position inside the area covered by the video.
std::array<float, 3> contentPixelAt(const FramePreprocessor& preprocessor, double relativeX, double relativeY)
{
    const QRect content = preprocessor.transform().contentRect();
    return pixelAt(preprocessor, content.x() + static_cast<int>(relativeX * content.width()),
                   content.y() + static_cast<int>(relativeY * content.height()));
}

/// Largest deviation of any pixel in the area covered by the video.
double maxContentDifference(const FramePreprocessor& preprocessor, const QColor& expected)
{
    double maximum = 0.0;
    const QRect content = preprocessor.transform().contentRect();
    for (int y = content.top(); y <= content.bottom(); ++y) {
        for (int x = content.left(); x <= content.right(); ++x) {
            maximum = std::max(maximum, difference(pixelAt(preprocessor, x, y), expected));
        }
    }
    return maximum;
}

/// True if everything outside the area covered by the video has the padding color.
bool isPaddingClean(const FramePreprocessor& preprocessor)
{
    const QRect content = preprocessor.transform().contentRect();
    const int length = modelLength(preprocessor);
    for (int y = 0; y < length; ++y) {
        for (int x = 0; x < length; ++x) {
            if (!content.contains(x, y) && pixelAt(preprocessor, x, y) != std::array{kPadding, kPadding, kPadding}) {
                return false;
            }
        }
    }
    return true;
}

void addFormatRows(const QList<PixelFormat>& formats)
{
    QTest::addColumn<PixelFormat>("pixelFormat");
    for (const PixelFormat format : formats) {
        QTest::newRow(qPrintable(QVideoFrameFormat::pixelFormatToString(format))) << format;
    }
}

}  // namespace

void FramePreprocessorTest::_testPixelFormats_data()
{
    addFormatRows({
        QVideoFrameFormat::Format_ARGB8888, QVideoFrameFormat::Format_XRGB8888, QVideoFrameFormat::Format_BGRA8888,
        QVideoFrameFormat::Format_BGRX8888, QVideoFrameFormat::Format_ABGR8888, QVideoFrameFormat::Format_XBGR8888,
        QVideoFrameFormat::Format_RGBA8888, QVideoFrameFormat::Format_RGBX8888, QVideoFrameFormat::Format_AYUV,
        QVideoFrameFormat::Format_YUV420P,  QVideoFrameFormat::Format_YV12,     QVideoFrameFormat::Format_YUV422P,
        QVideoFrameFormat::Format_NV12,     QVideoFrameFormat::Format_NV21,     QVideoFrameFormat::Format_YUYV,
        QVideoFrameFormat::Format_UYVY,     QVideoFrameFormat::Format_P010,     QVideoFrameFormat::Format_P016,
        QVideoFrameFormat::Format_Y8,       QVideoFrameFormat::Format_Y16,
    });
}

void FramePreprocessorTest::_testPixelFormats()
{
    QFETCH(PixelFormat, pixelFormat);

    const QSize size(64, 48);
    FramePreprocessor preprocessor(kModelSize);
    QVERIFY2(preprocessor.process(TestFrameSource{makeFormat(size, pixelFormat), quadrants(size)}.frame()),
             qPrintable(preprocessor.errorString()));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::None);
    QCOMPARE(preprocessor.tensor().size(), size_t{3 * 640 * 640});
    QCOMPARE(preprocessor.transform().contentRect(), QRect(0, 80, 640, 480));
    QVERIFY(isPaddingClean(preprocessor));

    const bool gray = pixelFormat == QVideoFrameFormat::Format_Y8 || pixelFormat == QVideoFrameFormat::Format_Y16;
    const auto expected = [gray](const QColor& color) -> std::array<double, 3> {
        if (gray) {
            const double luma = 0.299 * color.redF() + 0.587 * color.greenF() + 0.114 * color.blueF();
            return {luma, luma, luma};
        }
        return {color.redF(), color.greenF(), color.blueF()};
    };
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.25, 0.25), expected(Qt::red)), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.75, 0.25), expected(Qt::green)), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.25, 0.75), expected(Qt::blue)), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.75, 0.75), expected(Qt::white)), kColorTolerance);
}

void FramePreprocessorTest::_testColorSpaceAndRange_data()
{
    QTest::addColumn<QVideoFrameFormat::ColorSpace>("encodedSpace");
    QTest::addColumn<QVideoFrameFormat::ColorSpace>("taggedSpace");
    QTest::addColumn<QVideoFrameFormat::ColorRange>("encodedRange");
    QTest::addColumn<QVideoFrameFormat::ColorRange>("taggedRange");
    QTest::addColumn<int>("height");

    constexpr auto undefined = QVideoFrameFormat::ColorSpace_Undefined;
    constexpr auto bt601 = QVideoFrameFormat::ColorSpace_BT601;
    constexpr auto bt709 = QVideoFrameFormat::ColorSpace_BT709;
    constexpr auto bt2020 = QVideoFrameFormat::ColorSpace_BT2020;
    constexpr auto unknown = QVideoFrameFormat::ColorRange_Unknown;
    constexpr auto video = QVideoFrameFormat::ColorRange_Video;
    constexpr auto full = QVideoFrameFormat::ColorRange_Full;
    QTest::newRow("bt601-video") << bt601 << bt601 << video << video << 32;
    QTest::newRow("bt601-full") << bt601 << bt601 << full << full << 32;
    QTest::newRow("bt709-video") << bt709 << bt709 << video << video << 32;
    QTest::newRow("bt709-full") << bt709 << bt709 << full << full << 32;
    QTest::newRow("bt2020-video") << bt2020 << bt2020 << video << video << 32;
    QTest::newRow("untagged-sd") << bt601 << undefined << video << unknown << 576;
    QTest::newRow("untagged-hd") << bt709 << undefined << video << unknown << 720;
}

void FramePreprocessorTest::_testColorSpaceAndRange()
{
    QFETCH(QVideoFrameFormat::ColorSpace, encodedSpace);
    QFETCH(QVideoFrameFormat::ColorSpace, taggedSpace);
    QFETCH(QVideoFrameFormat::ColorRange, encodedRange);
    QFETCH(QVideoFrameFormat::ColorRange, taggedRange);
    QFETCH(int, height);

    const QSize size(16, height);
    const QColor color(200, 60, 30);
    const auto solid = [color](int, int) { return color; };
    const auto planes =
        TestFrameSource{makeFormat(size, QVideoFrameFormat::Format_NV12, encodedSpace, encodedRange), solid}.encode();
    const QVideoFrameFormat tagged = makeFormat(size, QVideoFrameFormat::Format_NV12, taggedSpace, taggedRange);

    FramePreprocessor preprocessor(QSize(64, 64));
    QVERIFY(preprocessor.process(QVideoFrame(std::make_unique<TestVideoBuffer>(tagged, planes))));
    QCOMPARE_LT(maxContentDifference(preprocessor, color), kColorTolerance);
}

void FramePreprocessorTest::_testRowPaddingIsIgnored_data()
{
    addFormatRows({QVideoFrameFormat::Format_NV12, QVideoFrameFormat::Format_YUV420P, QVideoFrameFormat::Format_YUV422P,
                   QVideoFrameFormat::Format_YUYV, QVideoFrameFormat::Format_P010, QVideoFrameFormat::Format_BGRA8888,
                   QVideoFrameFormat::Format_Y8});
}

void FramePreprocessorTest::_testRowPaddingIsIgnored()
{
    QFETCH(PixelFormat, pixelFormat);

    const QSize size(62, 46);
    const QVideoFrameFormat format = makeFormat(size, pixelFormat);
    FramePreprocessor tight(kModelSize);
    QVERIFY(tight.process(TestFrameSource{format, quadrants(size)}.frame()));

    for (const int rowPadding : {1, 2, 37, 194}) {
        FramePreprocessor padded(kModelSize);
        QVERIFY(padded.process(TestFrameSource{format, quadrants(size), rowPadding}.frame()));
        QVERIFY2(std::ranges::equal(padded.tensor(), tight.tensor()),
                 qPrintable(QStringLiteral("row padding %1 changed the result").arg(rowPadding)));
    }
}

void FramePreprocessorTest::_testOddSizes_data()
{
    QTest::addColumn<PixelFormat>("pixelFormat");
    QTest::addColumn<QSize>("size");

    for (const PixelFormat format :
         {QVideoFrameFormat::Format_NV12, QVideoFrameFormat::Format_YUV420P, QVideoFrameFormat::Format_YUV422P,
          QVideoFrameFormat::Format_YUYV, QVideoFrameFormat::Format_UYVY, QVideoFrameFormat::Format_P010,
          QVideoFrameFormat::Format_BGRA8888}) {
        for (const QSize size : {QSize(65, 48), QSize(64, 49), QSize(853, 481), QSize(5, 3), QSize(1, 1)}) {
            QTest::addRow("%s-%dx%d", qPrintable(QVideoFrameFormat::pixelFormatToString(format)), size.width(),
                          size.height())
                << format << size;
        }
    }
}

void FramePreprocessorTest::_testOddSizes()
{
    QFETCH(PixelFormat, pixelFormat);
    QFETCH(QSize, size);

    // A solid image: garbage picked up at the last column or row would show up as a deviating pixel.
    const QColor color(200, 60, 30);
    const TestFrameSource source{makeFormat(size, pixelFormat), [color](int, int) { return color; }, 3};
    FramePreprocessor preprocessor(QSize(160, 160));
    QVERIFY2(preprocessor.process(source.frame()), qPrintable(preprocessor.errorString()));
    QCOMPARE_LT(maxContentDifference(preprocessor, color), kColorTolerance);
}

void FramePreprocessorTest::_testChromaRoundedDown()
{
    // Some producers store only floor(size / 2) chroma samples for odd sizes.
    const QSize size(65, 49);
    const QColor color(200, 60, 30);
    const QVideoFrameFormat format = makeFormat(size, QVideoFrameFormat::Format_YUV420P);
    QList<TestVideoBuffer::Plane> planes = TestFrameSource{format, [color](int, int) { return color; }}.encode();
    for (int plane : {1, 2}) {
        planes[plane].data = QByteArray(32 * 24, planes[plane].data.front());
        planes[plane].bytesPerLine = 32;
    }

    FramePreprocessor preprocessor(QSize(160, 160));
    QVERIFY2(preprocessor.process(QVideoFrame(std::make_unique<TestVideoBuffer>(format, planes))),
             qPrintable(preprocessor.errorString()));
    QCOMPARE_LT(maxContentDifference(preprocessor, color), kColorTolerance);
}

void FramePreprocessorTest::_testRotationAndMirroring_data()
{
    QTest::addColumn<QtVideo::Rotation>("rotation");
    QTest::addColumn<bool>("mirrored");
    QTest::addColumn<QString>("expected");  // top-left, top-right, bottom-left, bottom-right

    QTest::newRow("0") << QtVideo::Rotation::None << false << "RGBW";
    QTest::newRow("90") << QtVideo::Rotation::Clockwise90 << false << "BRWG";
    QTest::newRow("180") << QtVideo::Rotation::Clockwise180 << false << "WBGR";
    QTest::newRow("270") << QtVideo::Rotation::Clockwise270 << false << "GWRB";
    QTest::newRow("0-mirrored") << QtVideo::Rotation::None << true << "GRWB";
    QTest::newRow("90-mirrored") << QtVideo::Rotation::Clockwise90 << true << "RBGW";
    QTest::newRow("180-mirrored") << QtVideo::Rotation::Clockwise180 << true << "BWRG";
    QTest::newRow("270-mirrored") << QtVideo::Rotation::Clockwise270 << true << "WGBR";
}

void FramePreprocessorTest::_testRotationAndMirroring()
{
    QFETCH(QtVideo::Rotation, rotation);
    QFETCH(bool, mirrored);
    QFETCH(QString, expected);

    const QSize size(64, 32);
    QVideoFrame frame = TestFrameSource{makeFormat(size, QVideoFrameFormat::Format_NV12), quadrants(size), 5}.frame();
    frame.setRotation(rotation);
    frame.setMirrored(mirrored);

    FramePreprocessor preprocessor(kModelSize);
    QVERIFY(preprocessor.process(frame));

    const bool portrait = rotation == QtVideo::Rotation::Clockwise90 || rotation == QtVideo::Rotation::Clockwise270;
    const LetterboxTransform expectedTransform(portrait ? size.transposed() : size, kModelSize);
    QCOMPARE(preprocessor.transform().contentRect(), expectedTransform.contentRect());
    QVERIFY(isPaddingClean(preprocessor));
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.25, 0.25), colorFromLetter(expected[0])), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.75, 0.25), colorFromLetter(expected[1])), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.25, 0.75), colorFromLetter(expected[2])), kColorTolerance);
    QCOMPARE_LT(difference(contentPixelAt(preprocessor, 0.75, 0.75), colorFromLetter(expected[3])), kColorTolerance);
}

void FramePreprocessorTest::_testViewportCrop()
{
    const QSize size(64, 48);
    QVideoFrameFormat format = makeFormat(size, QVideoFrameFormat::Format_BGRA8888);
    format.setViewport(QRect(34, 2, 28, 20));

    FramePreprocessor preprocessor(QSize(160, 160));
    QVERIFY(preprocessor.process(TestFrameSource{format, quadrants(size)}.frame()));
    const LetterboxTransform expectedTransform(QSize(28, 20), QSize(160, 160));
    QCOMPARE(preprocessor.transform().contentRect(), expectedTransform.contentRect());
    QCOMPARE_LT(maxContentDifference(preprocessor, Qt::green), kColorTolerance);
}

void FramePreprocessorTest::_testBilinearDownscale()
{
    // Halving the size places every output pixel between a black and a white column.
    const QSize size(16, 16);
    const auto stripes = [](int x, int) { return (x % 2) ? QColor(Qt::white) : QColor(Qt::black); };
    FramePreprocessor preprocessor(QSize(8, 8));
    QVERIFY(
        preprocessor.process(TestFrameSource{makeFormat(size, QVideoFrameFormat::Format_RGBA8888), stripes}.frame()));
    QCOMPARE_LT(maxContentDifference(preprocessor, QColor::fromRgbF(0.5f, 0.5f, 0.5f)), 0.001);
}

void FramePreprocessorTest::_testUnsupportedFormat_data()
{
    addFormatRows({QVideoFrameFormat::Format_YUV420P10, QVideoFrameFormat::Format_IMC1, QVideoFrameFormat::Format_Jpeg,
                   QVideoFrameFormat::Format_SamplerExternalOES, QVideoFrameFormat::Format_SamplerRect});
}

void FramePreprocessorTest::_testUnsupportedFormat()
{
    QFETCH(PixelFormat, pixelFormat);

    const QVideoFrame frame(std::make_unique<TestVideoBuffer>(makeFormat(QSize(64, 48), pixelFormat)));
    FramePreprocessor preprocessor(kModelSize);
    QVERIFY(!preprocessor.process(frame));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::UnsupportedFormat);
    QVERIFY(preprocessor.errorString().contains(QVideoFrameFormat::pixelFormatToString(pixelFormat)));
}

void FramePreprocessorTest::_testUnusableFrames()
{
    FramePreprocessor preprocessor(kModelSize);
    QVERIFY(!preprocessor.process(QVideoFrame()));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::InvalidFrame);

    const QVideoFrameFormat format = makeFormat(QSize(64, 48), QVideoFrameFormat::Format_BGRA8888);
    QVERIFY(!preprocessor.process(QVideoFrame(std::make_unique<TestVideoBuffer>(format))));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::NotCpuReadable);
    QVERIFY(!preprocessor.errorString().isEmpty());

    // A usable frame afterwards must clear the error.
    QVERIFY(preprocessor.process(TestFrameSource{format, quadrants(QSize(64, 48))}.frame()));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::None);
    QVERIFY(preprocessor.errorString().isEmpty());
}

void FramePreprocessorTest::_testTruncatedPlanes_data()
{
    QTest::addColumn<int>("plane");
    QTest::addColumn<int>("dataSize");
    QTest::addColumn<int>("bytesPerLine");

    QTest::newRow("luma-one-byte-short") << 0 << 64 * 48 - 1 << 64;
    QTest::newRow("chroma-one-byte-short") << 1 << 64 * 24 - 1 << 64;
    QTest::newRow("empty-chroma") << 1 << 0 << 64;
    QTest::newRow("narrow-stride") << 0 << 64 * 48 << 63;
    QTest::newRow("zero-stride") << 0 << 64 * 48 << 0;
}

void FramePreprocessorTest::_testTruncatedPlanes()
{
    QFETCH(int, plane);
    QFETCH(int, dataSize);
    QFETCH(int, bytesPerLine);

    const QSize size(64, 48);
    const QVideoFrameFormat format = makeFormat(size, QVideoFrameFormat::Format_NV12);
    QList<TestVideoBuffer::Plane> planes = TestFrameSource{format, quadrants(size)}.encode();
    planes[plane].data.resize(dataSize);
    planes[plane].bytesPerLine = bytesPerLine;

    FramePreprocessor preprocessor(kModelSize);
    QVERIFY(!preprocessor.process(QVideoFrame(std::make_unique<TestVideoBuffer>(format, planes))));
    QCOMPARE(preprocessor.error(), FramePreprocessor::Error::InvalidLayout);
}

void FramePreprocessorTest::_testBufferReuse()
{
    FramePreprocessor preprocessor(kModelSize);
    const float* const buffer = preprocessor.tensor().data();
    for (const QSize size : {QSize(64, 36), QSize(36, 64), QSize(64, 48), QSize(64, 48)}) {
        QVERIFY(preprocessor.process(
            TestFrameSource{makeFormat(size, QVideoFrameFormat::Format_NV12), quadrants(size)}.frame()));
        QCOMPARE(preprocessor.tensor().data(), buffer);
        QVERIFY2(isPaddingClean(preprocessor), "The previous frame is still visible in the padding");
    }
}

UT_REGISTER_TEST_LIGHTWEIGHT(FramePreprocessorTest, TestLabel::Unit, TestLabel::Utilities)
