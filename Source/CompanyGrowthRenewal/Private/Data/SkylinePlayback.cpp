#include "Data/SkylinePlayback.h"

void FSkylinePlayback::Start(const FSkylineRunResult& InResult)
{
	Result = InResult;
	NextIndex = 0;
	CurrentIndex = INDEX_NONE;
	bStarted = true;
	bSkipped = false;
}

int32 FSkylinePlayback::Advance()
{
	if (IsFinished()) return INDEX_NONE;
	CurrentIndex = NextIndex++;
	return CurrentIndex;
}

void FSkylinePlayback::SkipToEnd()
{
	bSkipped = true;
}

bool FSkylinePlayback::IsFinished() const
{
	return !bStarted || bSkipped || NextIndex >= Result.Floors.Num();
}

FSkylineBeatDurations FSkylinePlayback::GetBeat(const FSkylineBeatTuning& Tuning, int32 Index) const
{
	if (!Result.Floors.IsValidIndex(Index)) return FSkylineBeatDurations();

	return FSkylineBeatTimeline::ComputeFloorBeats(Tuning, Index, Result.Floors[Index].bBoss);
}
