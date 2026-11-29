// EDZ_Quests - the emote table: config names -> vanilla animation command ids.
// Upper-body gestures run as command modifiers on top of the standing pose (the NPC keeps its item in hands);
// full-body ones (salute, sit, campfire...) take over the whole body and hide the item in hands while they play.
// Looping poses are ended by the server after the hold time; one-shot gestures end by themselves.

class EDZ_QEmote
{
	string Name;
	int Command;        // DayZPlayerConstants.CMD_GESTUREMOD_* (additive) or CMD_GESTUREFB_* (full body)
	bool FullBody;
	int StanceMask;     // full body only
	bool Loops;         // held until ended
	bool HideHands;     // full body poses that look wrong with a rifle

	void EDZ_QEmote(string name, int cmd, bool fullBody, int stance, bool loops, bool hide)
	{
		Name = name;
		Command = cmd;
		FullBody = fullBody;
		StanceMask = stance;
		Loops = loops;
		HideHands = hide;
	}
}

class EDZ_QEmotes
{
	protected static ref array<ref EDZ_QEmote> s_Table;

	static void Build()
	{
		if (s_Table)
			return;
		s_Table = new array<ref EDZ_QEmote>;
		int erc = DayZPlayerConstants.STANCEMASK_ERECT;
		int cro = DayZPlayerConstants.STANCEMASK_CROUCH;
		// upper body, held until ended
		Add("greeting", DayZPlayerConstants.CMD_GESTUREMOD_GREETING, false, 0, true, false);
		Add("point", DayZPlayerConstants.CMD_GESTUREMOD_POINT, false, 0, true, false);
		Add("thumb", DayZPlayerConstants.CMD_GESTUREMOD_THUMB, false, 0, true, false);
		Add("thumbdown", DayZPlayerConstants.CMD_GESTUREMOD_THUMBDOWN, false, 0, true, false);
		Add("silence", DayZPlayerConstants.CMD_GESTUREMOD_SILENCE, false, 0, true, false);
		Add("taunt", DayZPlayerConstants.CMD_GESTUREMOD_TAUNT, false, 0, true, false);
		Add("timeout", DayZPlayerConstants.CMD_GESTUREMOD_TIMEOUT, false, 0, true, false);
		Add("heart", DayZPlayerConstants.CMD_GESTUREMOD_HEART, false, 0, true, false);
		Add("facepalm", DayZPlayerConstants.CMD_GESTUREMOD_FACEPALM, false, 0, true, false);
		Add("watching", DayZPlayerConstants.CMD_GESTUREMOD_WATCHING, false, 0, true, false);
		Add("hold", DayZPlayerConstants.CMD_GESTUREMOD_HOLD, false, 0, true, false);
		Add("listening", DayZPlayerConstants.CMD_GESTUREMOD_LISTENING, false, 0, true, false);
		Add("pointself", DayZPlayerConstants.CMD_GESTUREMOD_POINTSELF, false, 0, true, false);
		Add("lookatme", DayZPlayerConstants.CMD_GESTUREMOD_LOOKATME, false, 0, true, false);
		Add("okay", DayZPlayerConstants.CMD_GESTUREMOD_OKAY, false, 0, true, false);
		// upper body, one shot
		Add("throat", DayZPlayerConstants.CMD_GESTUREMOD_THROAT, false, 0, false, false);
		Add("clap", DayZPlayerConstants.CMD_GESTUREMOD_CLAP, false, 0, false, false);
		Add("dab", DayZPlayerConstants.CMD_GESTUREMOD_DABBING, false, 0, false, false);
		Add("move", DayZPlayerConstants.CMD_GESTUREMOD_MOVE, false, 0, false, false);
		Add("down", DayZPlayerConstants.CMD_GESTUREMOD_DOWN, false, 0, false, false);
		Add("come", DayZPlayerConstants.CMD_GESTUREMOD_COME, false, 0, false, false);
		Add("kiss", DayZPlayerConstants.CMD_GESTUREMOD_TAUNTKISS, false, 0, false, false);
		Add("elbow", DayZPlayerConstants.CMD_GESTUREMOD_TAUNTELBOW, false, 0, false, false);
		Add("think", DayZPlayerConstants.CMD_GESTUREMOD_TAUNTTHINK, false, 0, false, false);
		Add("nod", DayZPlayerConstants.CMD_GESTUREMOD_NODHEAD, false, 0, false, false);
		Add("shake", DayZPlayerConstants.CMD_GESTUREMOD_SHAKEHEAD, false, 0, false, false);
		Add("shrug", DayZPlayerConstants.CMD_GESTUREMOD_SHRUG, false, 0, false, false);
		// full body
		Add("salute", DayZPlayerConstants.CMD_GESTUREFB_SALUTE, true, erc, true, false);
		Add("sos", DayZPlayerConstants.CMD_GESTUREFB_SOS, true, erc, true, true);
		Add("dance", DayZPlayerConstants.CMD_GESTUREFB_DANCE, true, erc, false, true);
		Add("campfire", DayZPlayerConstants.CMD_GESTUREFB_CAMPFIRE, true, cro, true, true);
		Add("sit", DayZPlayerConstants.CMD_GESTUREFB_SITA, true, cro, true, true);
		Add("sitb", DayZPlayerConstants.CMD_GESTUREFB_SITB, true, cro, true, true);
		Add("kneel", DayZPlayerConstants.CMD_GESTUREFB_KNEEL, true, cro, true, true);
		Add("lie", DayZPlayerConstants.CMD_GESTUREFB_LYINGDOWN, true, cro, true, true);
	}

	protected static void Add(string name, int cmd, bool fullBody, int stance, bool loops, bool hide)
	{
		s_Table.Insert(new EDZ_QEmote(name, cmd, fullBody, stance, loops, hide));
	}

	static EDZ_QEmote Find(string name)
	{
		Build();
		string n = EDZ_QUtil.Lower(name);
		n = n.Trim();
		if (n == "wave")
			n = "greeting";
		foreach (EDZ_QEmote e : s_Table)
		{
			if (e.Name == n)
				return e;
		}
		return null;
	}

	static string Names()
	{
		Build();
		string s = "";
		foreach (EDZ_QEmote e : s_Table)
		{
			if (s != "")
				s += ", ";
			s += e.Name;
		}
		return s;
	}
}
