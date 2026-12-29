local Base = {
    extends = "Node",
    class_name = "ParentFixtureBase",
    speed = 7,
    hello = function(self, name) return "hello " .. name end,
    who = function(self) return "base" end,
    _ready = function(self) self.visits = (self.visits or 0) + 1 end,
    count_visits = function(self) return self.visits or 0 end,
}
return gdclass(Base)
