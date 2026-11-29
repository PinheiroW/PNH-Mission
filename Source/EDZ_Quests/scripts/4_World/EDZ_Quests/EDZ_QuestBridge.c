class EDZ_QuestServerAPI
{
protected static ref EDZ_QuestServerAPI s_Impl;
static EDZ_QuestServerAPI Impl()
{
if (!s_Impl)
s_Impl = new EDZ_QuestServerAPI();
return s_Impl;
}
static void Register(EDZ_QuestServerAPI impl)
{
s_Impl = impl;
}
bool IsDressing() { return false; }
bool IsStaticGiver(Object o) { return false; }
void OnKill(Object killer, Object victim) {}
void OnAction(ActionData ad) {}
void OnCraft(PlayerBase player, string recipeName, TStringArray results) {}
void OnDrive(PlayerBase player) {}
void OnRPC(PlayerBase player, PlayerIdentity sender, ParamsReadContext ctx) {}
}
class EDZ_QuestClientAPI
{
protected static ref EDZ_QuestClientAPI s_Impl;
static EDZ_QuestClientAPI Impl()
{
if (!s_Impl)
s_Impl = new EDZ_QuestClientAPI();
return s_Impl;
}
static void Register(EDZ_QuestClientAPI impl)
{
s_Impl = impl;
}
string NpcNameAt(vector pos) { return ""; }
string StaticGiverPrompt(vector pos) { return ""; }
void OpenMenu(string mode) {}
void OnRPC(ParamsReadContext ctx) {}
}
