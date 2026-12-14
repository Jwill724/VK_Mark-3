#ifndef RT_HIT_PUSH_GLSL
#define RT_HIT_PUSH_GLSL

// Same byte layout as RTArgsPush on the C++ side.
layout(push_constant) uniform RTHitPush
{
	uint countSource; // RTArgsPush::raySlot. 0 = hit queue hitCount, N = RT ray slot N - 1 (ray sort)
	uint argsSlot;    // INDIRECT_DISPATCH_SLOT_* written by scan / wave advance
	uint groupSize;   // 64, matches the trace and shade local size
	uint capacity;    // per-client ray capacity
} hp;

#endif
