extends Node

trait NestedTrait:
	func func_of_nested_trait(): pass

trait ExampleTrait:
	uses NestedTrait
	func func_of_trait() -> int: return nonexistent

class ExampleClass:
	uses ExampleTrait

	func func_of➡
