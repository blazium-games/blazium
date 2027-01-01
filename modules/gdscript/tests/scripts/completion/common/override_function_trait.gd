extends Node

trait NestedTrait:
	func func_of_nested_trait(): pass

trait ExampleTrait:
	uses NestedTrait
	func func_of_trait(a: int) -> void: pass
	func func_of_trait_bodyless() -> int
	func func_of_trait_implemented(): pass
	static func func_of_trait_static(): pass
	func func_of_trait_shadowed(): pass

class ExampleClass:
	uses ExampleTrait

	var func_of_trait_shadowed: int

	func func_of_trait_implemented(): pass

	func func_of➡
