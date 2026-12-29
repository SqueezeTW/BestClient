#ifndef GAME_CLIENT_COMPONENTS_RICHBOT_RICHBOT_H
#define GAME_CLIENT_COMPONENTS_RICHBOT_RICHBOT_H

#include <engine/console.h>
#include <game/client/component.h>

#include "richbot_sim.h"

class CRichBot : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }
	void OnConsoleInit() override;
	void OnReset() override;
	void OnMapLoad() override;
	// true: ввод для этой тии уже заполнен ботом
	bool OnSnapInput(int *pData, bool Dummy, int *pSize);

private:
	static void ConToggle(IConsole::IResult *pResult, void *pUserData);
	static void ConBudget(IConsole::IResult *pResult, void *pUserData);
	static void ConAuto(IConsole::IResult *pResult, void *pUserData);
	static void ConGoal(IConsole::IResult *pResult, void *pUserData);
	static void ConGoalClear(IConsole::IResult *pResult, void *pUserData);
	static void ConDebug(IConsole::IResult *pResult, void *pUserData);

	void Say(const char *pText);

	bool CanRun() const;
	void Think();
	void Stop();
	void BuildMap();

	bool m_Enabled = false;
	bool m_Driving = false;
	bool m_aRelease[2] = {false, false};
	bool m_MapDirty = true;
	int m_BudgetMs = 5;
	int m_LastTick = -1;
	int m_aReload[2] = {0, 0};
	int m_aFire[2] = {0, 0};
	int m_aOutDir[2] = {0, 0};
	int m_aOutJump[2] = {0, 0};
	int m_aOutHook[2] = {0, 0};
	int m_aOutX[2] = {0, 0};
	int m_aOutY[2] = {-1, -1};
	richbot::V m_Anchor;
	bool m_HasAnchor = false;
	richbot::CMap m_Map;
	richbot::CPlanner m_Planner;

	bool m_Auto = false;
	bool m_PathDirty = true;
	int m_Goal = -1; // тайл цели, заданный игроком; -1 = финиш карты
	richbot::CPath m_Path;
	float m_BestDist = 1e9f;
	int m_StuckTicks = 0;

	// отладка: насколько предсказание бота расходится с игрой
	bool m_Debug = false;
	bool m_HasPredicted = false;
	richbot::CState m_Predicted;
	float m_ErrSum = 0, m_ErrMax = 0;
	int m_ErrCount = 0;
};

#endif
