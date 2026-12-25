# MountainCore (Rocket Jump Technology Ltd)

https://github.com/rossturner/mountaincore, MIT License (LICENSE.txt). Read on 2026-12-25; no file of it is kept here.

`CrownLife.inl` takes over in C++, for other numbers of people and other works:

- the order in which a settler decides (`GoalPriority`, `GoalQueue`, `goals.json`): needs that cannot wait, then what the hour is for, then work;
- an action after another, each with what follows when it fails (`Goal`, `AssignedGoal`);
- needs in percent that fall by the hour, with the hours that they last (`NeedsComponent`), and hours of the day for sleep, meals, work and leisure (`schedules.json`);
- how work is chosen: urgency, then trade, then distance (`PotentialJobSorter`, `JobRequestHandler`);
- claims on wares and places, and the check that gives work back that nobody is at (`ItemAllocationComponent`, `HaulingAllocation`, `JobStore`).
