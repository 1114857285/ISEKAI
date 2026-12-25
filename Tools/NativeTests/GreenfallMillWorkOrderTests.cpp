// Compile-time data/contract checks; does not launch the Runtime or simulate physics.
#include "IsekaiGreenfallMillScene.h"

using namespace IsekaiGreenfallMillWorkOrder;

constexpr bool WaitAndPayOnce() {
    State order;
    if (!Valid(order) || Apply(order,Action::StartSluice,true).code!=ResultCode::NeedsGrain ||
        Apply(order,Action::DeliverSack,true).code!=ResultCode::NoSack) return false;
    if (!Apply(order,Action::LoadHopper,true).changed || order.rawGrainRemaining!=6 ||
        Apply(order,Action::LoadHopper,true).code!=ResultCode::HopperAlreadyOccupied ||
        Apply(order,Action::DeliverSack,true).code!=ResultCode::NeedsMilling) return false;
    if (!Apply(order,Action::StartSluice,true).changed || Advance(order,-1) ||
        Advance(order,BatchMilliseconds-1) || order.remainingMilliseconds!=1 ||
        Apply(order,Action::DeliverSack,true).code!=ResultCode::AlreadyMilling) return false;
    if (!Advance(order,1) || Advance(order,1) || !Valid(order) ||
        Apply(order,Action::StartSluice,true).code!=ResultCode::DeliverExistingSack ||
        Apply(order,Action::DeliverSack,false).code!=ResultCode::LedgerFull || order.stage!=Stage::SackReady) return false;
    if (Apply(order,Action::DeliverSack,true).wage!=DeliveryWage || order.deliveredFlourSacks!=1 ||
        Apply(order,Action::DeliverSack,true).wage!=0) return false;
    return Valid(order);
}
constexpr bool FiniteAndInvalid() {
    State mutableOrder;
    int paid=0;
    for (int i=0;i<InitialGrain/GrainPerBatch;++i) {
        if (!Apply(mutableOrder,Action::LoadHopper,true).changed ||
            !Apply(mutableOrder,Action::StartSluice,true).changed ||
            !Advance(mutableOrder,BatchMilliseconds)) return false;
        paid+=Apply(mutableOrder,Action::DeliverSack,true).wage;
    }
    if (!Valid(mutableOrder) || mutableOrder.rawGrainRemaining!=0 ||
        paid!=DeliveryWage*InitialGrain/GrainPerBatch ||
        Apply(mutableOrder,Action::LoadHopper,true).code!=ResultCode::NoGrain) return false;
    // A corrupted save cannot award another sack or replenish stock.
    mutableOrder.rawGrainRemaining=-1;
    return !Valid(mutableOrder) && !Advance(mutableOrder,300) &&
        Apply(mutableOrder,Action::LoadHopper,true).code==ResultCode::Unavailable;
}
static_assert(WaitAndPayOnce());
static_assert(FiniteAndInvalid());
