local Middle = {
    extends = "ParentFixtureBase",
    class_name = "ParentFixtureMiddle",
    middle_visits = function(self) return self.visits or 0 end,
    who = function(self) return self.super.who() .. " middle" end,
    from_middle = function(self) return self:hello("middle") end,
    middle_speed = function(self) return self.speed end,
}
return gdclass(Middle)
