#pragma once

#include "CoreMinimal.h"

namespace DisciplineIconPaths
{
	inline const TCHAR* GetPath(int32 ActiveSlot, int32 ProfileCount = 6)
	{
		static const TCHAR* const Paths[] =
		{
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_Plan.T_EmployeeHomeSkill_Plan"),
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_Dev.T_EmployeeHomeSkill_Dev"),
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_Art.T_EmployeeHomeSkill_Art"),
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_Sound.T_EmployeeHomeSkill_Sound"),
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_Server.T_EmployeeHomeSkill_Server"),
			TEXT("/Game/CompanyGrowth/UI/Textures/EmployeeWindow/SkillIcons/T_EmployeeHomeSkill_QA.T_EmployeeHomeSkill_QA")
		};
		if (ProfileCount <= 0 || ProfileCount > 6 || ActiveSlot < 0 || ActiveSlot >= ProfileCount)
		{
			return nullptr;
		}
		if (ProfileCount == 3)
		{
			if (ActiveSlot == 1)
			{
				return TEXT("/Game/CompanyGrowth/UI/Textures/ButtonIcon/Menu/T_MenuIcon_Gear.T_MenuIcon_Gear");
			}
			if (ActiveSlot == 2) { return Paths[5]; }
		}
		return Paths[ActiveSlot];
	}
}
