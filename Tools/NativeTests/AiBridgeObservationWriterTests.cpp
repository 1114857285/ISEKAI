#include "../../AiBridgeObservationWriter.h"

#include <atomic>
#include <cstdint>
#include <future>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void Require(bool condition,const char* reason) {
	if (!condition) throw std::runtime_error(reason);
}
}

int main() {
	using namespace std::chrono_literals;
	using Writer=AiBridgeObservationWriter;
	Writer writer;
	std::string probe="ownership";
	Require(!writer.Push(probe) && probe=="ownership","inactive writer consumed input");

	std::vector<std::string> output;
	Require(writer.Start([&](const std::string& row) { output.push_back(row); return row!="failed"; }),"start failed");
	for (const char* text:{"frame-1","failed","frame-3"}) {
		std::string row=text;
		Require(writer.Push(row),"entry not accepted");
	}
	const auto first=writer.Stop();
	Require((output==std::vector<std::string>{"frame-1","failed","frame-3"}) && first.written==2 && first.failed==1,
		"stop lost order, a record, or actual sink status");
	Require(writer.Stop().written==0,"idle stop reused another lifetime's count");

	std::promise<void> started, unblocked;
	const auto allowedToWrite=unblocked.get_future().share();
	std::size_t order=0;
	std::atomic_bool correctOrder{true};
	Require(writer.Start([&](const std::string& row) {
		if (order==0) { started.set_value(); allowedToWrite.wait(); }
		if (row!=std::to_string(order)) correctOrder=false;
		++order;
		return true;
	}),"restart failed");
	for (std::size_t i=0;i<Writer::MaxRecords;++i) {
		std::string row=std::to_string(i);
		Require(writer.Push(row),"bounded queue did not accept its capacity");
	}
	started.get_future().get();
	auto overflow=std::async(std::launch::async,[&] {
		std::string row=std::to_string(Writer::MaxRecords);
		return writer.Push(row);
	});
	const auto stalled=overflow.wait_for(35ms)==std::future_status::timeout;
	unblocked.set_value();
	const auto accepted=overflow.get();
	const auto drained=writer.Stop();
	Require(stalled && accepted && drained.written==Writer::MaxRecords+1 && drained.producerWaits==1 &&
		drained.peakRecords==Writer::MaxRecords && correctOrder,"backpressure lost original order or frame");

	std::size_t oversizedBytes=0;
	Require(writer.Start([&](const std::string& row) { oversizedBytes=row.size(); return true; }),"large observation startup");
	std::string huge(Writer::MaxBytes+1,'x');
	Require(writer.Push(huge),"single oversized observation was dropped");
	const auto oversize=writer.Stop();
	Require(oversize.written==1 && oversize.peakRecords==1 && oversize.peakBytes==Writer::MaxBytes+1 &&
		oversizedBytes==Writer::MaxBytes+1,"single oversized observation changed bytes");

	// The other consumer moves a full sampled frame, not a pointer into the
	// currently presented scene. Receipts must represent the actual sink result.
	struct SnapshotRow {
		uint64_t session=0,frame=0,tick=0;
		std::string json;
		std::size_t size() const { return sizeof(SnapshotRow)+json.size(); }
	};
	AiObservationArchiveWriter<SnapshotRow> snapshots;
	std::promise<void> writing, releaseWrite;
	const auto mayWrite=releaseWrite.get_future().share();
	std::vector<SnapshotRow> checked;
	Require(snapshots.Start([&](const SnapshotRow& row) {
		if (row.frame==8) { writing.set_value(); mayWrite.wait(); }
		checked.push_back(row);
		return row.frame!=9;
	}),"snapshot archive did not start");
	SnapshotRow row{37,8,440,"{\"value\":8}"};
	const bool firstAccepted=snapshots.Push(row);
	if (firstAccepted) writing.get_future().wait();
	row={37,9,441,"{\"value\":9}"};
	const bool secondAccepted=snapshots.Push(row);
	row={81,99,147,"{\"currentWorld\":true}"};
	releaseWrite.set_value();
	const auto receipts=snapshots.Stop();
	Require(firstAccepted && secondAccepted && checked.size()==2 && checked[0].session==37 && checked[0].frame==8 &&
		checked[0].tick==440 && checked[0].json=="{\"value\":8}" && checked[1].frame==9 && checked[1].tick==441 &&
		checked[1].json=="{\"value\":9}" && receipts.written==1 && receipts.failed==1,
		"session identity, FIFO, full payload or actual completed status changed");
	std::cout<<"Bridge asynchronous observation writer: FIFO, backpressure, session drain and failures passed.\n";
}
