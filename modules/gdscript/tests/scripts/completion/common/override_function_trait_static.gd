extends Node

trait ExampleTrait:
	func func_of_trait(a: int) -> void: pass
	static func func_of_trait_static(): pass

class ExampleClass:
	uses ExampleTrait

	static func ➡
