#include <cassert>
#include <cmath>

#include "vision_result_cache.hpp"

using smart_glasses::VisionDetection;
using smart_glasses::VisionResult;
using smart_glasses::VisionResultCache;

namespace {

VisionDetection box(int category, float score, int x, int y, int w, int h)
{
    return VisionDetection{category, score, x, y, w, h};
}

VisionResult result_with(const VisionDetection *detections, size_t count)
{
    VisionResult result{};
    result.detection_count = count;
    for (size_t i = 0; i < count && i < smart_glasses::kMaxVisionDetections; ++i) {
        result.detections[i] = detections[i];
    }
    return result;
}

void test_valid_frame_is_published_as_one_snapshot()
{
    VisionResultCache cache;
    const VisionDetection detections[] = {
        box(0, 0.82F, 10, 20, 30, 40),
        box(2, 0.71F, 40, 50, 60, 70),
    };

    assert(cache.publish(result_with(detections, 2), 1234));
    const VisionResult snapshot = cache.latest();

    assert(snapshot.sequence == 1);
    assert(snapshot.timestamp_ms == 1234);
    assert(snapshot.detection_count == 2);
    assert(snapshot.detections[1].category == 2);
}

void test_invalid_boxes_are_discarded_without_poisoning_valid_ones()
{
    VisionResultCache cache;
    const VisionDetection detections[] = {
        box(0, 0.82F, 10, 20, 30, 40),
        box(9, 0.90F, 1, 2, 3, 4),
        box(1, NAN, 1, 2, 3, 4),
        box(2, 0.45F, 1, 2, 0, 4),
    };

    assert(cache.publish(result_with(detections, 4), 22));
    const VisionResult snapshot = cache.latest();

    assert(snapshot.detection_count == 1);
    assert(snapshot.detections[0].category == 0);
    assert(cache.rejected_detection_count() == 3);
}

void test_empty_result_is_a_valid_new_frame()
{
    VisionResultCache cache;
    assert(cache.publish(VisionResult{}, 80));
    const VisionResult snapshot = cache.latest();
    assert(snapshot.sequence == 1);
    assert(snapshot.detection_count == 0);
}

void test_oversized_frame_is_rejected_and_keeps_the_last_good_snapshot()
{
    VisionResultCache cache;
    const VisionDetection first[] = {box(1, 0.9F, 1, 2, 3, 4)};
    assert(cache.publish(result_with(first, 1), 1));

    VisionResult malformed{};
    malformed.detection_count = smart_glasses::kMaxVisionDetections + 1;
    assert(!cache.publish(malformed, 2));

    const VisionResult snapshot = cache.latest();
    assert(snapshot.sequence == 1);
    assert(snapshot.timestamp_ms == 1);
    assert(snapshot.detection_count == 1);
    assert(cache.rejected_frame_count() == 1);
}

}  // namespace

int main()
{
    test_valid_frame_is_published_as_one_snapshot();
    test_invalid_boxes_are_discarded_without_poisoning_valid_ones();
    test_empty_result_is_a_valid_new_frame();
    test_oversized_frame_is_rejected_and_keeps_the_last_good_snapshot();
    return 0;
}
