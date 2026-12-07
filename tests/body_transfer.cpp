#include <rstd/test/gtest.hpp>
import lihttpto;
using namespace rstd::prelude;
using namespace rstd::literals;
using namespace lihttpto;
using Bytes = rstd::bytes::Bytes;

struct TransferSource {
    using Error = i32;
    usize reads {};
    usize writes {};
    bool  fail {};
    bool  ordered { true };
    auto  next() -> rstd::async::coro<Result<Option<Bytes>, Error>> {
        if (reads != writes) ordered = false;
        if (fail) co_return Err(i32(11));
        if (reads == usize(3)) co_return Ok<Option<Bytes>>(None());
        ++reads;
        co_return Ok(Some(Bytes::copy_from_slice("abc"_str.as_bytes())));
    }
};
struct TransferSink {
    using Error = i32;
    TransferSource& source;
    bool            fail {};
    auto            write(Bytes bytes) -> rstd::async::coro<Result<empty, Error>> {
        co_await rstd::async::sleep(rstd::time::Duration::from_millis(u64(1)));
        if (fail) co_return Err(i32(12));
        EXPECT_EQ(bytes.len(), usize(3));
        ++source.writes;
        co_return Ok(empty {});
    }
};
static_assert(BodySource<TransferSource>);
static_assert(BodySink<TransferSink>);
static_assert(! BodySource<i32>);
static_assert(! BodySink<i32>);

TEST(BodyTransfer, AwaitsEachWriteBeforeReadingAgain) {
    auto frames = rstd::async::FrameAllocator::try_make({ .record_allocations = true }).unwrap();
    {
        auto runtime = rstd::async::RuntimeBuilder::multi_thread()
                           .worker_threads(usize(1))
                           .frame_allocator(rstd::alloc::SharedAllocator::make(frames.clone()))
                           .enable_all()
                           .build()
                           .unwrap();
        TransferSource source;
        TransferSink   sink { source };
        auto           task = runtime.handle().spawn_with([&] {
            const auto before   = frames.snapshot().records.live_allocations;
            auto       transfer = transfer_body(source, sink);
            EXPECT_GT(frames.snapshot().records.live_allocations, before);
            return transfer;
        });
        EXPECT_EQ(runtime.block_on(rstd::move(task)).unwrap().unwrap(), u64(9));
        EXPECT_TRUE(source.ordered);
        EXPECT_EQ(source.writes, usize(3));
    }
    EXPECT_EQ(frames.snapshot().records.live_allocations, usize());
}
TEST(BodyTransfer, PreservesSourceAndSinkErrorsWithoutReadingAhead) {
    auto runtime = rstd::async::RuntimeBuilder::current_thread().enable_all().build().unwrap();
    runtime.block_on_with([]() -> rstd::async::coro<void> {
        TransferSource source;
        TransferSink   sink { source, true };
        auto           write_error = (co_await transfer_body(source, sink)).unwrap_err();
        EXPECT_EQ(write_error.as_Sink().error, i32(12));
        EXPECT_EQ(source.reads, usize(1));
        source.reads    = usize();
        source.fail     = true;
        auto read_error = (co_await transfer_body(source, sink)).unwrap_err();
        EXPECT_EQ(read_error.as_Source().error, i32(11));
        EXPECT_EQ(source.reads, usize());
    });
}

TEST(BodyCollect, BoundedCollectionPreservesSourceError) {
    auto runtime = rstd::async::RuntimeBuilder::current_thread().enable_all().build().unwrap();
    runtime.block_on_with([]() -> rstd::async::coro<void> {
        auto bytes = (co_await collect_body(TransferSource {}, usize(9))).unwrap();
        EXPECT_EQ(rstd::str_::from_utf8(bytes.as_slice()).unwrap(), "abcabcabc"_str);
        auto too_large = co_await collect_body(TransferSource {}, usize(8));
        EXPECT_TRUE(too_large.unwrap_err().is_TooLarge());
        TransferSource failed;
        failed.fail = true;
        auto error  = (co_await collect_body(rstd::move(failed), usize(9))).unwrap_err();
        EXPECT_EQ(error.as_Source().error, i32(11));
    });
}

TEST(BodyCollect, CollectedBytesKeepTheirAllocator) {
    using namespace rstd::alloc;
    auto frames  = rstd::async::FrameAllocator::try_make({ .record_allocations = true }).unwrap();
    auto runtime = rstd::async::RuntimeBuilder::current_thread()
                       .frame_allocator(SharedAllocator::make(frames.clone()))
                       .enable_all()
                       .build()
                       .unwrap();
    auto owner   = SharedTrackingAllocator<VirtualMemoryAllocator>::make(VirtualMemoryAllocator {});
    {
        auto collected = runtime.block_on_with([&] {
            const auto before    = frames.snapshot().records.live_allocations;
            auto       allocator = SharedAllocator::make(owner.clone());
            auto       collect   = collect_body(TransferSource {}, usize(9), rstd::move(allocator));
            EXPECT_GT(frames.snapshot().records.live_allocations, before);
            return collect;
        });
        auto bytes     = rstd::move(collected).unwrap();
        EXPECT_EQ(bytes.as_slice(), "abcabcabc"_str.as_bytes());
        EXPECT_EQ(bytes.capacity(), usize(9));
        EXPECT_TRUE(owner.snapshot().live_bytes >= u64(9));
        EXPECT_TRUE(owner.upstream_statistics().mapped_bytes >= usize(9));
        EXPECT_EQ(frames.snapshot().records.live_allocations, usize());
    }
    EXPECT_EQ(owner.snapshot().live_bytes, u64());
    EXPECT_EQ(owner.upstream_statistics().mapped_bytes, usize());
    auto too_large = runtime.block_on_with([&] {
        return collect_body(TransferSource {}, usize(8), SharedAllocator::make(owner.clone()));
    });
    EXPECT_TRUE(too_large.unwrap_err().is_TooLarge());
    EXPECT_EQ(owner.snapshot().live_bytes, u64());

    auto denied = BudgetAllocator<>::try_make(usize()).unwrap();
    auto fail   = runtime.block_on_with([&] {
        return collect_body(TransferSource {}, usize(9), SharedAllocator::make(denied.clone()));
    });
    EXPECT_TRUE(fail.unwrap_err().is_Allocation());
    EXPECT_EQ(denied.statistics().live_bytes, usize());
}
