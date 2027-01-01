extends Node

trait ExampleTrait:
	func func_of_trait_a(a: int) -> int # Comment.
	## Documentation comment.
	func func_of_trait_b()

	# Another comment.
	func func_of_trait_c() -> Array[int]

class ExampleClass:
	uses ExampleTrait

	func func_of➡
