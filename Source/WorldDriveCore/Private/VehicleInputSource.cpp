#include "VehicleInputSource.h"

IVehicleInputSource* VehicleInputRouting::SelectActiveSource(TConstArrayView<IVehicleInputSource*> SourcesByPriority)
{
	for (IVehicleInputSource* Source : SourcesByPriority)
	{
		if (Source && Source->IsAvailable())
		{
			return Source;
		}
	}
	return nullptr;
}
