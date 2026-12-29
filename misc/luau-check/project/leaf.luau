local Leaf = {
    extends = "ParentFixtureMiddle",
    class_name = "ParentFixtureLeaf",
    leaf_visits = function(self) return self.visits or 0 end,
    who = function(self) return self.super.who() .. " leaf" end,
    from_leaf = function(self) return self:hello("leaf") end,
    leaf_speed = function(self) return self.speed end,
}
return gdclass(Leaf)
